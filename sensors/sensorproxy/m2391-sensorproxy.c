#include <libssc.h>
#include <gio/gio.h>
#include <glib-unix.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define BUS_NAME      "net.hadess.SensorProxy"
#define OBJECT_PATH   "/net/hadess/SensorProxy"
#define IFACE_NAME    "net.hadess.SensorProxy"
#define CONFIG_PATH   "/etc/m2391-sensorproxy.conf"

static const gchar introspection_xml[] =
    "<node>"
    "  <interface name='net.hadess.SensorProxy'>"
    "    <property type='b' name='HasAccelerometer' access='read'/>"
    "    <property type='s' name='AccelerometerOrientation' access='read'/>"
    "    <property type='b' name='HasAmbientLight' access='read'/>"
    "    <property type='s' name='LightLevelUnit' access='read'/>"
    "    <property type='d' name='LightLevel' access='read'/>"
    "    <property type='b' name='HasProximity' access='read'/>"
    "    <property type='b' name='ProximityNear' access='read'/>"
    "    <method name='ClaimAccelerometer'/>"
    "    <method name='ReleaseAccelerometer'/>"
    "    <method name='ClaimLight'/>"
    "    <method name='ReleaseLight'/>"
    "    <method name='ClaimProximity'/>"
    "    <method name='ReleaseProximity'/>"
    "  </interface>"
    "</node>";

/* Configurable calibration/tuning parameters */
typedef struct {
    gboolean swap_xy;
    gboolean invert_x;
    gboolean invert_y;
    gboolean allow_bottom_up;
    gdouble  axis_threshold;   /* m/s^2 minimum dominant axis */
    gdouble  axis_ratio;       /* dominant / secondary hysteresis ratio */
    gdouble  flat_z_max;       /* m/s^2 ignore updates when flatter than this */
    gdouble  ema_alpha;        /* low-pass filter weight */
    guint    debounce_ms;      /* steady time before switching */
} Config;

static Config g_cfg = {
    .swap_xy         = FALSE,
    .invert_x        = FALSE,
    .invert_y        = FALSE,
    .allow_bottom_up = FALSE,
    .axis_threshold  = 5.5,
    .axis_ratio      = 1.45,
    .flat_z_max      = 8.2,
    .ema_alpha       = 0.35,
    .debounce_ms     = 350,
};

static GDBusNodeInfo *g_introspection = NULL;
static GDBusConnection *g_conn = NULL;
static GMainLoop *g_loop = NULL;
static GHashTable *g_accel_clients = NULL; /* sender -> GUINT_TO_POINTER(count) */
static guint g_owner_id = 0;
static guint g_reg_id = 0;
static guint g_watch_id = 0;
static guint g_retry_src = 0;
static guint g_debounce_src = 0;

static SSCSensorAccelerometer *g_accel = NULL;
static gboolean g_sensor_busy = FALSE;
static gboolean g_sensor_open = FALSE;

static gboolean g_have_ema = FALSE;
static gdouble g_fx = 0.0, g_fy = 0.0, g_fz = 0.0;
static const gchar *g_current_orient = "normal";
static const gchar *g_pending_orient = NULL;

static void load_config(void)
{
    FILE *fp = fopen(CONFIG_PATH, "r");
    if (!fp) return;
    char line[128];
    while (fgets(line, sizeof(line), fp)) {
        char *hash = strchr(line, '#');
        if (hash) *hash = '\0';
        char key[64], val[64];
        if (sscanf(line, " %63[^= ] = %63s", key, val) != 2) continue;
        if (strcmp(key, "swap_xy") == 0) g_cfg.swap_xy = (atoi(val) != 0);
        else if (strcmp(key, "invert_x") == 0) g_cfg.invert_x = (atoi(val) != 0);
        else if (strcmp(key, "invert_y") == 0) g_cfg.invert_y = (atoi(val) != 0);
        else if (strcmp(key, "allow_bottom_up") == 0) g_cfg.allow_bottom_up = (atoi(val) != 0);
        else if (strcmp(key, "axis_threshold") == 0) g_cfg.axis_threshold = strtod(val, NULL);
        else if (strcmp(key, "axis_ratio") == 0) g_cfg.axis_ratio = strtod(val, NULL);
        else if (strcmp(key, "flat_z_max") == 0) g_cfg.flat_z_max = strtod(val, NULL);
        else if (strcmp(key, "ema_alpha") == 0) g_cfg.ema_alpha = strtod(val, NULL);
        else if (strcmp(key, "debounce_ms") == 0) g_cfg.debounce_ms = (guint)strtoul(val, NULL, 10);
    }
    fclose(fp);
    g_message("Loaded config: swap_xy=%d invert_x=%d invert_y=%d allow_bottom_up=%d thr=%.2f ratio=%.2f flat_z=%.2f ema=%.2f debounce=%ums",
              g_cfg.swap_xy, g_cfg.invert_x, g_cfg.invert_y, g_cfg.allow_bottom_up,
              g_cfg.axis_threshold, g_cfg.axis_ratio, g_cfg.flat_z_max, g_cfg.ema_alpha, g_cfg.debounce_ms);
}

static void emit_orientation_changed(const gchar *new_orient)
{
    g_current_orient = new_orient;
    g_message("Orientation -> %s (filtered accel: %.2f, %.2f, %.2f)",
              g_current_orient, g_fx, g_fy, g_fz);
    if (!g_conn) return;

    GVariantBuilder changed;
    g_variant_builder_init(&changed, G_VARIANT_TYPE_VARDICT);
    g_variant_builder_add(&changed, "{sv}", "AccelerometerOrientation",
                          g_variant_new_string(g_current_orient));

    GVariantBuilder invalidated;
    g_variant_builder_init(&invalidated, G_VARIANT_TYPE_STRING_ARRAY);

    GError *err = NULL;
    if (!g_dbus_connection_emit_signal(
            g_conn,
            NULL,
            OBJECT_PATH,
            "org.freedesktop.DBus.Properties",
            "PropertiesChanged",
            g_variant_new("(sa{sv}as)", IFACE_NAME, &changed, &invalidated),
            &err)) {
        g_warning("Failed to emit PropertiesChanged: %s", err ? err->message : "unknown");
        g_clear_error(&err);
    }
}

static void cancel_debounce(void)
{
    if (g_debounce_src) {
        g_source_remove(g_debounce_src);
        g_debounce_src = 0;
    }
    g_pending_orient = NULL;
}

static gboolean on_debounce_timeout(gpointer ud)
{
    (void)ud;
    g_debounce_src = 0;
    if (g_pending_orient && g_strcmp0(g_pending_orient, g_current_orient) != 0) {
        emit_orientation_changed(g_pending_orient);
    }
    g_pending_orient = NULL;
    return G_SOURCE_REMOVE;
}

static const gchar *classify_orientation(gdouble x, gdouble y, gdouble z)
{
    gdouble norm = sqrt(x * x + y * y + z * z);
    if (norm < 4.0 || norm > 18.0) return NULL;          /* free-fall or hard shake */
    if (fabs(z) > g_cfg.flat_z_max) return NULL;         /* lying flat on table */

    gdouble ax = g_cfg.swap_xy ? y : x;
    gdouble ay = g_cfg.swap_xy ? x : y;
    if (g_cfg.invert_x) ax = -ax;
    if (g_cfg.invert_y) ay = -ay;

    gdouble abx = fabs(ax);
    gdouble aby = fabs(ay);
    gdouble thr = g_cfg.axis_threshold;
    gdouble ratio = g_cfg.axis_ratio;

    if (aby >= thr && aby >= abx * ratio) {
        if (ay > 0.0) return "normal";
        return g_cfg.allow_bottom_up ? "bottom-up" : NULL;
    }
    if (abx >= thr && abx >= aby * ratio) {
        /* Standard Android/QCOM SSC:
         * Top edge left (CCW 90) -> right edge is UP -> ax > 0 -> "right-up"
         * Top edge right (CW 90) -> left edge is UP  -> ax < 0 -> "left-up"
         */
        return (ax > 0.0) ? "right-up" : "left-up";
    }
    return NULL; /* dead zone near 45 deg */
}

static void on_accel_measurement(SSCSensorAccelerometer *s, gfloat x, gfloat y, gfloat z, gpointer ud)
{
    (void)s; (void)ud;
    if (!g_have_ema) {
        g_fx = x; g_fy = y; g_fz = z;
        g_have_ema = TRUE;
    } else {
        gdouble a = g_cfg.ema_alpha;
        g_fx = g_fx + a * (x - g_fx);
        g_fy = g_fy + a * (y - g_fy);
        g_fz = g_fz + a * (z - g_fz);
    }

    const gchar *cand = classify_orientation(g_fx, g_fy, g_fz);
    if (!cand || g_strcmp0(cand, g_current_orient) == 0) {
        cancel_debounce();
        return;
    }
    if (g_pending_orient && g_strcmp0(cand, g_pending_orient) == 0) {
        return; /* debounce already running for this candidate */
    }
    cancel_debounce();
    g_pending_orient = cand;
    g_debounce_src = g_timeout_add(g_cfg.debounce_ms, on_debounce_timeout, NULL);
}

static void ensure_sensor_state(void);

static gboolean on_retry_open(gpointer ud)
{
    (void)ud;
    g_retry_src = 0;
    ensure_sensor_state();
    return G_SOURCE_REMOVE;
}

static void schedule_retry(void)
{
    if (g_retry_src) return;
    if (g_hash_table_size(g_accel_clients) == 0) return;
    g_retry_src = g_timeout_add_seconds(3, on_retry_open, NULL);
}

static void on_close_done(GObject *src, GAsyncResult *res, gpointer ud)
{
    (void)ud;
    GError *err = NULL;
    ssc_sensor_accelerometer_close_finish(SSC_SENSOR_ACCELEROMETER(src), res, &err);
    g_clear_error(&err);
    if (g_accel == SSC_SENSOR_ACCELEROMETER(src)) {
        g_clear_object(&g_accel);
        g_sensor_open = FALSE;
        g_sensor_busy = FALSE;
        g_have_ema = FALSE;
        g_message("Closed SSC accelerometer (idle)");
    } else {
        g_object_unref(src);
    }
    ensure_sensor_state();
}

static void on_open_done(GObject *src, GAsyncResult *res, gpointer ud)
{
    (void)ud;
    GError *err = NULL;
    gboolean ok = ssc_sensor_accelerometer_open_finish(SSC_SENSOR_ACCELEROMETER(src), res, &err);
    if (g_accel != SSC_SENSOR_ACCELEROMETER(src)) {
        g_clear_error(&err);
        g_object_unref(src);
        return;
    }
    g_sensor_busy = FALSE;
    if (!ok) {
        g_warning("Failed to open SSC accelerometer: %s", err ? err->message : "unknown");
        g_clear_error(&err);
        g_clear_object(&g_accel);
        g_sensor_open = FALSE;
        schedule_retry();
        return;
    }
    g_sensor_open = TRUE;
    g_have_ema = FALSE;
    g_message("Opened SSC accelerometer (claimed by %u client(s))",
              g_hash_table_size(g_accel_clients));
    ensure_sensor_state();
}

static void ensure_sensor_state(void)
{
    guint n = g_hash_table_size(g_accel_clients);
    if (n > 0) {
        if (g_sensor_open || g_sensor_busy) return;
        if (g_retry_src) {
            g_source_remove(g_retry_src);
            g_retry_src = 0;
        }
        GError *err = NULL;
        g_accel = ssc_sensor_accelerometer_new_sync(NULL, &err);
        if (!g_accel) {
            g_warning("Failed to create SSC accelerometer: %s", err ? err->message : "unknown");
            g_clear_error(&err);
            schedule_retry();
            return;
        }
        g_signal_connect(g_accel, "measurement", G_CALLBACK(on_accel_measurement), NULL);
        g_sensor_busy = TRUE;
        ssc_sensor_accelerometer_open(g_accel, NULL, on_open_done, NULL);
    } else {
        if (g_retry_src) {
            g_source_remove(g_retry_src);
            g_retry_src = 0;
        }
        cancel_debounce();
        if (g_sensor_open && g_accel && !g_sensor_busy) {
            g_sensor_busy = TRUE;
            ssc_sensor_accelerometer_close(g_accel, NULL, on_close_done, NULL);
        }
    }
}

static void on_name_owner_changed(GDBusConnection *conn,
                                  const gchar *sender_name,
                                  const gchar *object_path,
                                  const gchar *interface_name,
                                  const gchar *signal_name,
                                  GVariant *parameters,
                                  gpointer ud)
{
    (void)conn; (void)sender_name; (void)object_path;
    (void)interface_name; (void)signal_name; (void)ud;
    const gchar *name = NULL, *old_owner = NULL, *new_owner = NULL;
    g_variant_get(parameters, "(&s&s&s)", &name, &old_owner, &new_owner);
    if (new_owner && new_owner[0] == '\0' && name && g_hash_table_remove(g_accel_clients, name)) {
        g_message("Client %s vanished; remaining=%u", name, g_hash_table_size(g_accel_clients));
        ensure_sensor_state();
    }
}

static void handle_method_call(GDBusConnection *conn,
                               const gchar *sender,
                               const gchar *object_path,
                               const gchar *interface_name,
                               const gchar *method_name,
                               GVariant *parameters,
                               GDBusMethodInvocation *invocation,
                               gpointer ud)
{
    (void)conn; (void)object_path; (void)interface_name; (void)parameters; (void)ud;

    if (g_strcmp0(method_name, "ClaimAccelerometer") == 0) {
        guint cnt = GPOINTER_TO_UINT(g_hash_table_lookup(g_accel_clients, sender));
        g_hash_table_replace(g_accel_clients, g_strdup(sender), GUINT_TO_POINTER(cnt + 1));
        g_message("ClaimAccelerometer by %s (clients=%u)", sender, g_hash_table_size(g_accel_clients));
        ensure_sensor_state();
        g_dbus_method_invocation_return_value(invocation, NULL);
        return;
    }
    if (g_strcmp0(method_name, "ReleaseAccelerometer") == 0) {
        guint cnt = GPOINTER_TO_UINT(g_hash_table_lookup(g_accel_clients, sender));
        if (cnt <= 1) g_hash_table_remove(g_accel_clients, sender);
        else g_hash_table_replace(g_accel_clients, g_strdup(sender), GUINT_TO_POINTER(cnt - 1));
        g_message("ReleaseAccelerometer by %s (clients=%u)", sender, g_hash_table_size(g_accel_clients));
        ensure_sensor_state();
        g_dbus_method_invocation_return_value(invocation, NULL);
        return;
    }
    if (g_strcmp0(method_name, "ClaimLight") == 0 ||
        g_strcmp0(method_name, "ReleaseLight") == 0 ||
        g_strcmp0(method_name, "ClaimProximity") == 0 ||
        g_strcmp0(method_name, "ReleaseProximity") == 0) {
        g_dbus_method_invocation_return_value(invocation, NULL);
        return;
    }

    g_dbus_method_invocation_return_error(invocation, G_DBUS_ERROR,
                                          G_DBUS_ERROR_UNKNOWN_METHOD,
                                          "Unknown method: %s", method_name);
}

static GVariant *handle_get_property(GDBusConnection *conn,
                                     const gchar *sender,
                                     const gchar *object_path,
                                     const gchar *interface_name,
                                     const gchar *property_name,
                                     GError **error,
                                     gpointer ud)
{
    (void)conn; (void)sender; (void)object_path; (void)interface_name; (void)error; (void)ud;
    if (g_strcmp0(property_name, "HasAccelerometer") == 0)
        return g_variant_new_boolean(TRUE);
    if (g_strcmp0(property_name, "AccelerometerOrientation") == 0)
        return g_variant_new_string(g_current_orient);
    if (g_strcmp0(property_name, "HasAmbientLight") == 0)
        return g_variant_new_boolean(FALSE);
    if (g_strcmp0(property_name, "LightLevelUnit") == 0)
        return g_variant_new_string("lux");
    if (g_strcmp0(property_name, "LightLevel") == 0)
        return g_variant_new_double(0.0);
    if (g_strcmp0(property_name, "HasProximity") == 0)
        return g_variant_new_boolean(FALSE);
    if (g_strcmp0(property_name, "ProximityNear") == 0)
        return g_variant_new_boolean(FALSE);
    return NULL;
}

static const GDBusInterfaceVTable g_vtable = {
    handle_method_call,
    handle_get_property,
    NULL,
    { NULL }
};

static void on_bus_acquired(GDBusConnection *conn, const gchar *name, gpointer ud)
{
    (void)name; (void)ud;
    g_conn = g_object_ref(conn);
    GError *err = NULL;
    g_reg_id = g_dbus_connection_register_object(
        conn,
        OBJECT_PATH,
        g_introspection->interfaces[0],
        &g_vtable,
        NULL,
        NULL,
        &err);
    if (g_reg_id == 0) {
        g_critical("Failed to register object: %s", err ? err->message : "unknown");
        g_clear_error(&err);
        g_main_loop_quit(g_loop);
        return;
    }
    g_watch_id = g_dbus_connection_signal_subscribe(
        conn,
        "org.freedesktop.DBus",
        "org.freedesktop.DBus",
        "NameOwnerChanged",
        "/org/freedesktop/DBus",
        NULL,
        G_DBUS_SIGNAL_FLAGS_NONE,
        on_name_owner_changed,
        NULL,
        NULL);
}

static void on_name_acquired(GDBusConnection *conn, const gchar *name, gpointer ud)
{
    (void)conn; (void)ud;
    g_message("Acquired D-Bus name: %s", name);
}

static void on_name_lost(GDBusConnection *conn, const gchar *name, gpointer ud)
{
    (void)conn; (void)ud;
    g_warning("Lost D-Bus name: %s", name);
    g_main_loop_quit(g_loop);
}

static gboolean on_signal(gpointer ud)
{
    (void)ud;
    g_main_loop_quit(g_loop);
    return G_SOURCE_REMOVE;
}

int main(void)
{
    load_config();
    g_accel_clients = g_hash_table_new_full(g_str_hash, g_str_equal, g_free, NULL);
    g_introspection = g_dbus_node_info_new_for_xml(introspection_xml, NULL);
    g_assert(g_introspection != NULL);

    g_loop = g_main_loop_new(NULL, FALSE);
    g_unix_signal_add(SIGTERM, on_signal, NULL);
    g_unix_signal_add(SIGINT, on_signal, NULL);

    g_owner_id = g_bus_own_name(
        G_BUS_TYPE_SYSTEM,
        BUS_NAME,
        G_BUS_NAME_OWNER_FLAGS_NONE,
        on_bus_acquired,
        on_name_acquired,
        on_name_lost,
        NULL,
        NULL);

    g_main_loop_run(g_loop);

    cancel_debounce();
    if (g_retry_src) g_source_remove(g_retry_src);
    if (g_accel && g_sensor_open) {
        ssc_sensor_accelerometer_close(g_accel, NULL, NULL, NULL);
        for (int i = 0; i < 6; i++) {
            while (g_main_context_iteration(NULL, FALSE)) {}
            g_usleep(15000);
        }
    }
    g_clear_object(&g_accel);
    if (g_conn && g_watch_id) g_dbus_connection_signal_unsubscribe(g_conn, g_watch_id);
    if (g_conn && g_reg_id) g_dbus_connection_unregister_object(g_conn, g_reg_id);
    if (g_owner_id) g_bus_unown_name(g_owner_id);
    g_clear_object(&g_conn);
    g_dbus_node_info_unref(g_introspection);
    g_hash_table_destroy(g_accel_clients);
    g_main_loop_unref(g_loop);
    return 0;
}
