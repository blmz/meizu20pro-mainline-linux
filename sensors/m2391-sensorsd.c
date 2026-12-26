#include <libssc.h>
#include <libssc-sensor-magnetometer.h>
#include <libssc-sensor-gyroscope.h>
#include <glib.h>
#include <glib-unix.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <time.h>
#include <unistd.h>

#define LEASE_PATH "/run/m2391-sensors.lease"
#define STATE_PATH "/run/m2391-sensors.json"
#define STATE_TMP  "/run/m2391-sensors.json.tmp"
#define LEASE_TTL_SEC 6
#define MAG_CAL_PATH "/etc/m2391-mag-cal.json"

static double g_bx = 0, g_by = 0, g_bz = 0, g_hd_off = 0;
static time_t g_cal_mtime = 0;

static void reload_mag_cal(void)
{
    struct stat st;
    if (stat(MAG_CAL_PATH, &st) != 0) {
        g_bx = g_by = g_bz = g_hd_off = 0;
        g_cal_mtime = 0;
        return;
    }
    if (st.st_mtime == g_cal_mtime) return;
    FILE *fp = fopen(MAG_CAL_PATH, "r");
    if (!fp) return;
    char buf[512];
    size_t n = fread(buf, 1, sizeof(buf) - 1, fp);
    fclose(fp);
    buf[n] = '\0';
    double bx=0, by=0, bz=0, off=0;
    char *q;
    if ((q = strstr(buf, "\"bx\"")) && (q = strchr(q, ':'))) bx = strtod(q + 1, NULL);
    if ((q = strstr(buf, "\"by\"")) && (q = strchr(q, ':'))) by = strtod(q + 1, NULL);
    if ((q = strstr(buf, "\"bz\"")) && (q = strchr(q, ':'))) bz = strtod(q + 1, NULL);
    if ((q = strstr(buf, "\"offset_deg\"")) && (q = strchr(q, ':'))) off = strtod(q + 1, NULL);
    g_bx = bx; g_by = by; g_bz = bz; g_hd_off = off;
    g_cal_mtime = st.st_mtime;
    g_message("Loaded mag cal: bias=(%.2f, %.2f, %.2f) uT offset=%.1f deg", g_bx, g_by, g_bz, g_hd_off);
}

static volatile gboolean g_running = TRUE;
static gboolean g_sensors_open = FALSE;

static SSCSensorAccelerometer *s_accel = NULL;
static SSCSensorGyroscope     *s_gyro  = NULL;
static SSCSensorMagnetometer  *s_mag   = NULL;
static SSCSensorCompass       *s_comp  = NULL;
static SSCSensorLight         *s_light = NULL;
static SSCSensorProximity     *s_prox  = NULL;

static gboolean has_accel = FALSE, has_gyro = FALSE, has_mag = FALSE;
static gboolean has_comp = FALSE, has_light = FALSE, has_prox = FALSE;
static double ax = 0, ay = 0, az = 0;
static double gx = 0, gy = 0, gz = 0;
static double mx = 0, my = 0, mz = 0;
static double ssc_heading = 0;
static double lux = 0;
static gboolean prox_near = FALSE;
static gboolean have_filt = FALSE;
static double f_heading = 0, f_pitch = 0, f_roll = 0;
static guint64 sample_cnt = 0;

static void on_accel(SSCSensorAccelerometer *s, gfloat x, gfloat y, gfloat z, gpointer ud)
{
    (void)s; (void)ud;
    ax = x; ay = y; az = z;
    has_accel = TRUE;
    sample_cnt++;
}

static void on_gyro(SSCSensorGyroscope *s, gfloat x, gfloat y, gfloat z, gpointer ud)
{
    (void)s; (void)ud;
    gx = x; gy = y; gz = z;
    has_gyro = TRUE;
}

static void on_mag(SSCSensorMagnetometer *s, gfloat x, gfloat y, gfloat z, gpointer ud)
{
    (void)s; (void)ud;
    mx = x; my = y; mz = z;
    has_mag = TRUE;
}

static void on_compass(SSCSensorCompass *s, gfloat h, gpointer ud)
{
    (void)s; (void)ud;
    ssc_heading = h;
    has_comp = TRUE;
}

static void on_light(SSCSensorLight *s, gfloat v, gpointer ud)
{
    (void)s; (void)ud;
    lux = v;
    has_light = TRUE;
}

static void on_prox(SSCSensorProximity *s, gboolean near, gpointer ud)
{
    (void)s; (void)ud;
    prox_near = near;
    has_prox = TRUE;
}

static void on_open_done(GObject *src, GAsyncResult *res, gpointer ud)
{
    (void)src; (void)res; (void)ud;
}

static double norm_deg(double d)
{
    while (d < 0.0) d += 360.0;
    while (d >= 360.0) d -= 360.0;
    return d;
}

static double unwrap_lerp(double cur, double target, double alpha)
{
    double diff = target - cur;
    while (diff > 180.0) diff -= 360.0;
    while (diff < -180.0) diff += 360.0;
    return norm_deg(cur + alpha * diff);
}

static void compute_orientation(gboolean *ok_pr, gboolean *ok_hd,
                                double *out_pitch, double *out_roll, double *out_hd)
{
    *ok_pr = FALSE;
    *ok_hd = FALSE;
    if (!has_accel) return;

    double an = sqrt(ax*ax + ay*ay + az*az);
    if (an < 1.0) return;

    double raw_pitch = atan2(ay, sqrt(ax*ax + az*az)) * 180.0 / M_PI;
    double raw_roll  = atan2(-ax, sqrt(ay*ay + az*az)) * 180.0 / M_PI;

    double raw_hd = 0.0;
    if (has_mag) {
        double gxn = ax / an, gyn = ay / an, gzn = az / an;
        double cmx = mx - g_bx, cmy = my - g_by, cmz = mz - g_bz;
        double ex = cmy * gzn - cmz * gyn;
        double ey = cmz * gxn - cmx * gzn;
        double ez = cmx * gyn - cmy * gxn;
        double en = sqrt(ex*ex + ey*ey + ez*ez);
        if (en > 1e-3) {
            ex /= en; ey /= en; ez /= en;
            double nx = gyn * ez - gzn * ey;
            double ny = gzn * ex - gxn * ez;
            double nz = gxn * ey - gyn * ex;
            (void)nx; (void)nz;
            raw_hd = norm_deg(atan2(ey, ny) * 180.0 / M_PI + g_hd_off);
            *ok_hd = TRUE;
        }
    }

    if (!have_filt && *ok_hd) {
        f_pitch = raw_pitch;
        f_roll = raw_roll;
        f_heading = raw_hd;
        have_filt = TRUE;
    } else if (!have_filt) {
        f_pitch = raw_pitch;
        f_roll = raw_roll;
        have_filt = TRUE;
    } else {
        const double alpha = 0.28;
        f_pitch = f_pitch + alpha * (raw_pitch - f_pitch);
        f_roll  = f_roll  + alpha * (raw_roll  - f_roll);
        if (*ok_hd)
            f_heading = unwrap_lerp(f_heading, raw_hd, 0.25);
    }

    *ok_pr = TRUE;
    *out_pitch = f_pitch;
    *out_roll = f_roll;
    *out_hd = f_heading;
}

static void write_state(gboolean active)
{
    FILE *fp = fopen(STATE_TMP, "w");
    if (!fp) return;

    gboolean ok_pr = FALSE, ok_hd = FALSE;
    double pitch = 0, roll = 0, hd = 0;
    if (active) compute_orientation(&ok_pr, &ok_hd, &pitch, &roll, &hd);

    fprintf(fp, "{\"online\":%s,\"active\":%s,\"samples\":%llu",
            g_sensors_open ? "true" : "false",
            active ? "true" : "false",
            (unsigned long long)sample_cnt);
    if (ok_pr)
        fprintf(fp, ",\"pitch\":%.2f,\"roll\":%.2f", pitch, roll);
    else
        fprintf(fp, ",\"pitch\":null,\"roll\":null");
    if (ok_hd)
        fprintf(fp, ",\"heading\":%.1f", hd);
    else
        fprintf(fp, ",\"heading\":null");
    if (has_comp)
        fprintf(fp, ",\"ssc_heading\":%.1f", ssc_heading);
    else
        fprintf(fp, ",\"ssc_heading\":null");
    if (has_light)
        fprintf(fp, ",\"lux\":%.1f", lux);
    else
        fprintf(fp, ",\"lux\":null");
    if (has_prox)
        fprintf(fp, ",\"prox\":\"%s\"", prox_near ? "靠近 (NEAR)" : "远离 (FAR)");
    else
        fprintf(fp, ",\"prox\":null");
    if (has_accel)
        fprintf(fp, ",\"accel\":[%.3f,%.3f,%.3f]", ax, ay, az);
    else
        fprintf(fp, ",\"accel\":null");
    if (has_gyro)
        fprintf(fp, ",\"gyro\":[%.3f,%.3f,%.3f]", gx, gy, gz);
    else
        fprintf(fp, ",\"gyro\":null");
    if (has_mag)
        fprintf(fp, ",\"mag\":[%.2f,%.2f,%.2f],\"mag_raw\":[%.2f,%.2f,%.2f],\"mag_cal\":%s", mx - g_bx, my - g_by, mz - g_bz, mx, my, mz, g_cal_mtime ? "true" : "false");
    else
        fprintf(fp, ",\"mag\":null");
    fprintf(fp, ",\"ts\":%ld}\n", (long)time(NULL));
    fclose(fp);
    rename(STATE_TMP, STATE_PATH);
}

static void open_all(void)
{
    if (g_sensors_open) return;
    GError *err = NULL;

    s_accel = ssc_sensor_accelerometer_new_sync(NULL, &err);
    if (s_accel) {
        g_signal_connect(s_accel, "measurement", G_CALLBACK(on_accel), NULL);
        ssc_sensor_accelerometer_open(s_accel, NULL, on_open_done, NULL);
    } else { g_clear_error(&err); }

    s_gyro = ssc_sensor_gyroscope_new_sync(NULL, &err);
    if (s_gyro) {
        g_signal_connect(s_gyro, "measurement", G_CALLBACK(on_gyro), NULL);
        ssc_sensor_gyroscope_open(s_gyro, NULL, on_open_done, NULL);
    } else { g_clear_error(&err); }

    s_mag = ssc_sensor_magnetometer_new_sync(NULL, &err);
    if (s_mag) {
        g_signal_connect(s_mag, "measurement", G_CALLBACK(on_mag), NULL);
        ssc_sensor_magnetometer_open(s_mag, NULL, on_open_done, NULL);
    } else { g_clear_error(&err); }

    s_comp = ssc_sensor_compass_new_sync(NULL, &err);
    if (s_comp) {
        g_signal_connect(s_comp, "measurement", G_CALLBACK(on_compass), NULL);
        ssc_sensor_compass_open(s_comp, NULL, on_open_done, NULL);
    } else { g_clear_error(&err); }

    s_light = ssc_sensor_light_new_sync(NULL, &err);
    if (s_light) {
        g_signal_connect(s_light, "measurement", G_CALLBACK(on_light), NULL);
        ssc_sensor_light_open(s_light, NULL, on_open_done, NULL);
    } else { g_clear_error(&err); }

    s_prox = ssc_sensor_proximity_new_sync(NULL, &err);
    if (s_prox) {
        g_signal_connect(s_prox, "measurement", G_CALLBACK(on_prox), NULL);
        ssc_sensor_proximity_open(s_prox, NULL, on_open_done, NULL);
    } else { g_clear_error(&err); }

    g_sensors_open = (s_accel || s_gyro || s_mag || s_comp || s_light || s_prox);
    have_filt = FALSE;
    if (g_sensors_open)
        g_message("Opened SSC sensors async (accel=%d gyro=%d mag=%d comp=%d light=%d prox=%d)",
                  !!s_accel, !!s_gyro, !!s_mag, !!s_comp, !!s_light, !!s_prox);
}

static void close_all(void)
{
    if (!g_sensors_open) return;
    if (s_accel) ssc_sensor_accelerometer_close(s_accel, NULL, NULL, NULL);
    if (s_gyro)  ssc_sensor_gyroscope_close(s_gyro, NULL, NULL, NULL);
    if (s_mag)   ssc_sensor_magnetometer_close(s_mag, NULL, NULL, NULL);
    if (s_comp)  ssc_sensor_compass_close(s_comp, NULL, NULL, NULL);
    if (s_light) ssc_sensor_light_close(s_light, NULL, NULL, NULL);
    if (s_prox)  ssc_sensor_proximity_close(s_prox, NULL, NULL, NULL);
    for (int i = 0; i < 8; i++) {
        while (g_main_context_iteration(NULL, FALSE)) { }
        g_usleep(15000);
    }
    g_clear_object(&s_accel);
    g_clear_object(&s_gyro);
    g_clear_object(&s_mag);
    g_clear_object(&s_comp);
    g_clear_object(&s_light);
    g_clear_object(&s_prox);
    g_sensors_open = FALSE;
    has_accel = has_gyro = has_mag = has_comp = has_light = has_prox = FALSE;
    g_message("Closed SSC sensors (idle)");
}

static gboolean lease_active(void)
{
    struct stat st;
    if (stat(LEASE_PATH, &st) != 0) return FALSE;
    return (time(NULL) - st.st_mtime) <= LEASE_TTL_SEC;
}

static gboolean sig_cb(gpointer ud)
{
    (void)ud;
    g_running = FALSE;
    return G_SOURCE_REMOVE;
}

int main(void)
{
    g_unix_signal_add(SIGTERM, sig_cb, NULL);
    g_unix_signal_add(SIGINT, sig_cb, NULL);
    write_state(FALSE);

    gint64 last_write = 0;
    while (g_running) {
        gboolean want = lease_active();
        if (want && !g_sensors_open) {
            open_all();
            last_write = 0;
        } else if (!want && g_sensors_open) {
            close_all();
            write_state(FALSE);
            last_write = g_get_monotonic_time();
        }
        while (g_main_context_iteration(NULL, FALSE)) { }
        gint64 now = g_get_monotonic_time();
        if (now - last_write >= 120000) {
            reload_mag_cal();
            write_state(want && g_sensors_open);
            last_write = now;
        }
        g_usleep(20000);
    }
    close_all();
    write_state(FALSE);
    return 0;
}
