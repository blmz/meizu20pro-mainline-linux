// SPDX-License-Identifier: GPL-2.0-only
/*
 * Samsung E6 AMOLED CMD-mode DSC panel driver for Meizu 20 Pro (m2391).
 * Timing, PHY timings, PPS and init/off sequences decoded verbatim from
 * official m2391 dtbo-entry.9 (qcom,mdss_dsi_meizu_amoled_samsung_cmd).
 */

#include <linux/backlight.h>
#include <linux/delay.h>
#include <linux/gpio/consumer.h>
#include <linux/mod_devicetable.h>
#include <linux/module.h>
#include <linux/regulator/consumer.h>

#include <drm/display/drm_dsc.h>
#include <drm/display/drm_dsc_helper.h>
#include <drm/drm_mipi_dsi.h>
#include <drm/drm_modes.h>
#include <drm/drm_panel.h>

#define SAMSUNG_M2391_BL_MIN_BRIGHTNESS 6
#define SAMSUNG_M2391_BL_MAX_BRIGHTNESS 4095
#define SAMSUNG_M2391_BL_DEFAULT        2048

struct samsung_m2391 {
	struct drm_panel panel;
	struct mipi_dsi_device *dsi;
	struct drm_dsc_config dsc;
	struct gpio_desc *reset_gpio;
	struct regulator_bulk_data *supplies;
	bool panel_enabled;
};

static const struct regulator_bulk_data samsung_m2391_supplies[] = {
	{ .supply = "vddio" },
	{ .supply = "vdd" },
	{ .supply = "vci" },
};

struct samsung_m2391_cmd {
	u8 dt;
	u16 delay;
	u8 len;
	u8 data[24];
};

/* Verbatim vendor DSC 1.1 PPS (timing@0, 1080x2400 @ 120Hz) */
static const u8 samsung_m2391_pps[128] = {
	0x11, 0x00, 0x00, 0x89, 0x30, 0x80, 0x09, 0x60, 0x04, 0x38, 0x00, 0x50,
	0x02, 0x1c, 0x02, 0x1c, 0x02, 0x00, 0x02, 0x52, 0x00, 0x20, 0x06, 0xee,
	0x00, 0x07, 0x00, 0x0f, 0x01, 0x85, 0x01, 0x46, 0x18, 0x00, 0x10, 0xf0,
	0x03, 0x0c, 0x20, 0x00, 0x06, 0x0b, 0x0b, 0x33, 0x0e, 0x1c, 0x2a, 0x38,
	0x46, 0x54, 0x62, 0x69, 0x70, 0x77, 0x79, 0x7b, 0x7d, 0x7e, 0x01, 0x02,
	0x01, 0x00, 0x09, 0x40, 0x09, 0xbe, 0x19, 0xfc, 0x19, 0xfa, 0x19, 0xf8,
	0x1a, 0x38, 0x1a, 0x78, 0x1a, 0xb6, 0x2a, 0xb6, 0x2a, 0xf4, 0x2a, 0xf4,
	0x4b, 0x34, 0x63, 0x74, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
	0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
	0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
	0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
};

/* Verbatim vendor on-command sequence (post-PPS) */
static const struct samsung_m2391_cmd samsung_m2391_on_cmds[] = {
	{ .dt = 0x39, .delay = 0, .len = 2, .data = { 0x9d, 0x01 } },
	{ .dt = 0x39, .delay = 10, .len = 2, .data = { 0x11, 0x00 } },
	{ .dt = 0x39, .delay = 0, .len = 3, .data = { 0xf0, 0x5a, 0x5a } },
	{ .dt = 0x39, .delay = 0, .len = 4, .data = { 0xb0, 0x00, 0x15, 0xb1 } },
	{ .dt = 0x39, .delay = 110, .len = 2, .data = { 0xb1, 0x40 } },
	{ .dt = 0x39, .delay = 0, .len = 2, .data = { 0x35, 0x00 } },
	{ .dt = 0x39, .delay = 0, .len = 5, .data = { 0x2a, 0x00, 0x00, 0x04, 0x37 } },
	{ .dt = 0x39, .delay = 0, .len = 5, .data = { 0x2b, 0x00, 0x00, 0x09, 0x5f } },
	{ .dt = 0x39, .delay = 0, .len = 3, .data = { 0xf0, 0x5a, 0x5a } },
	{ .dt = 0x39, .delay = 0, .len = 4, .data = { 0xb0, 0x00, 0x0d, 0xb9 } },
	{ .dt = 0x39, .delay = 0, .len = 3, .data = { 0xb9, 0xb1, 0x21 } },
	{ .dt = 0x39, .delay = 0, .len = 4, .data = { 0xb0, 0x00, 0x03, 0xf2 } },
	{ .dt = 0x39, .delay = 0, .len = 2, .data = { 0xf2, 0x57 } },
	{ .dt = 0x39, .delay = 0, .len = 4, .data = { 0xb0, 0x00, 0x18, 0xb9 } },
	{ .dt = 0x39, .delay = 0, .len = 2, .data = { 0xb9, 0x0f } },
	{ .dt = 0x39, .delay = 0, .len = 3, .data = { 0xf0, 0xa5, 0xa5 } },
	{ .dt = 0x39, .delay = 0, .len = 2, .data = { 0xf7, 0x0f } },
	{ .dt = 0x39, .delay = 0, .len = 3, .data = { 0xf0, 0x5a, 0x5a } },
	{ .dt = 0x39, .delay = 0, .len = 2, .data = { 0xc3, 0x01 } },
	{ .dt = 0x39, .delay = 0, .len = 3, .data = { 0xf0, 0xa5, 0xa5 } },
	{ .dt = 0x39, .delay = 0, .len = 3, .data = { 0xf0, 0x5a, 0x5a } },
	{ .dt = 0x39, .delay = 0, .len = 4, .data = { 0xb0, 0x00, 0x03, 0xf2 } },
	{ .dt = 0x15, .delay = 0, .len = 2, .data = { 0xf2, 0x50 } },
	{ .dt = 0x39, .delay = 0, .len = 4, .data = { 0xb0, 0x00, 0x17, 0xbd } },
	{ .dt = 0x15, .delay = 0, .len = 2, .data = { 0xbd, 0x61 } },
	{ .dt = 0x39, .delay = 0, .len = 4, .data = { 0xb0, 0x00, 0x09, 0xcb } },
	{ .dt = 0x15, .delay = 0, .len = 2, .data = { 0xcb, 0x50 } },
	{ .dt = 0x39, .delay = 0, .len = 4, .data = { 0xb0, 0x00, 0x05, 0xf2 } },
	{ .dt = 0x39, .delay = 0, .len = 4, .data = { 0xf2, 0x20, 0x00, 0x10 } },
	{ .dt = 0x39, .delay = 0, .len = 4, .data = { 0xb0, 0x00, 0x08, 0xf2 } },
	{ .dt = 0x39, .delay = 0, .len = 3, .data = { 0xf2, 0x1a, 0x70 } },
	{ .dt = 0x39, .delay = 0, .len = 3, .data = { 0x60, 0x08, 0x00 } },
	{ .dt = 0x39, .delay = 0, .len = 4, .data = { 0xb0, 0x00, 0x44, 0xf2 } },
	{ .dt = 0x39, .delay = 0, .len = 2, .data = { 0xf2, 0x00 } },
	{ .dt = 0x39, .delay = 0, .len = 4, .data = { 0xb0, 0x00, 0x34, 0x6a } },
	{ .dt = 0x39, .delay = 0, .len = 2, .data = { 0x6a, 0x00 } },
	{ .dt = 0x39, .delay = 0, .len = 2, .data = { 0xf7, 0x0f } },
	{ .dt = 0x39, .delay = 0, .len = 3, .data = { 0xf0, 0xa5, 0xa5 } },
	{ .dt = 0x39, .delay = 0, .len = 3, .data = { 0xf0, 0x5a, 0x5a } },
	{ .dt = 0x39, .delay = 0, .len = 3, .data = { 0xf1, 0x5a, 0x5a } },
	{ .dt = 0x39, .delay = 0, .len = 3, .data = { 0xfc, 0x5a, 0x5a } },
	{ .dt = 0x39, .delay = 0, .len = 4, .data = { 0xb0, 0x00, 0x0c, 0xc2 } },
	{ .dt = 0x39, .delay = 0, .len = 3, .data = { 0xc2, 0x60, 0x09 } },
	{ .dt = 0x39, .delay = 0, .len = 2, .data = { 0x53, 0x28 } },
	{ .dt = 0x39, .delay = 0, .len = 3, .data = { 0x51, 0x00, 0x00 } },
	{ .dt = 0x39, .delay = 0, .len = 2, .data = { 0xf7, 0x0f } },
	{ .dt = 0x39, .delay = 0, .len = 3, .data = { 0xfc, 0x5a, 0x5a } },
	{ .dt = 0x39, .delay = 0, .len = 3, .data = { 0xf1, 0x5a, 0x5a } },
	{ .dt = 0x39, .delay = 0, .len = 3, .data = { 0xf0, 0x5a, 0x5a } },
	{ .dt = 0x05, .delay = 0, .len = 2, .data = { 0x29, 0x00 } },
};

/* Verbatim vendor off-command sequence */
static const struct samsung_m2391_cmd samsung_m2391_off_cmds[] = {
	{ .dt = 0x15, .delay = 20, .len = 2, .data = { 0x28, 0x00 } },
	{ .dt = 0x39, .delay = 0, .len = 3, .data = { 0x9f, 0xa5, 0xa5 } },
	{ .dt = 0x39, .delay = 0, .len = 3, .data = { 0xfc, 0x5a, 0x5a } },
	{ .dt = 0x15, .delay = 0, .len = 2, .data = { 0x10, 0x00 } },
	{ .dt = 0x39, .delay = 0, .len = 4, .data = { 0xb0, 0x02, 0x2c, 0xcb } },
	{ .dt = 0x39, .delay = 101, .len = 2, .data = { 0xcb, 0x88 } },
};

static inline struct samsung_m2391 *to_samsung_m2391(struct drm_panel *panel)
{
	return container_of(panel, struct samsung_m2391, panel);
}

static int samsung_m2391_send_cmds(struct mipi_dsi_device *dsi,
				   const struct samsung_m2391_cmd *cmds,
				   size_t count)
{
	size_t i;
	int ret;

	for (i = 0; i < count; i++) {
		const struct samsung_m2391_cmd *c = &cmds[i];

		if (c->data[0] == 0x9d && c->len == 2) {
			ret = mipi_dsi_compression_mode(dsi, !!c->data[1]);
		} else if (c->data[0] == 0x11) {
			ret = mipi_dsi_dcs_exit_sleep_mode(dsi);
		} else if (c->data[0] == 0x29) {
			ret = mipi_dsi_dcs_set_display_on(dsi);
		} else if (c->data[0] == 0x28) {
			ret = mipi_dsi_dcs_set_display_off(dsi);
		} else if (c->data[0] == 0x10) {
			ret = mipi_dsi_dcs_enter_sleep_mode(dsi);
		} else if (c->dt == 0x05) {
			ret = mipi_dsi_dcs_write_buffer(dsi, c->data, 1);
		} else {
			ret = mipi_dsi_dcs_write_buffer(dsi, c->data, c->len);
		}
		if (ret < 0) {
			dev_err(&dsi->dev, "DCS cmd[%zu] 0x%02x (dt=0x%02x) failed: %d\n",
				i, c->data[0], c->dt, ret);
			return ret;
		}
		if (c->delay)
			msleep(c->delay);
	}

	return 0;
}

static int samsung_m2391_bl_write(struct mipi_dsi_device *dsi, u16 brightness)
{
	unsigned long mode_flags = dsi->mode_flags;
	unsigned int i;
	int ret = 0;

	dsi->mode_flags |= MIPI_DSI_MODE_LPM;
	for (i = 0; i < 3; i++) {
		{
			u8 bl_cmd[3] = { 0x51, (brightness >> 8) & 0x0f, brightness & 0xff };
			ret = mipi_dsi_dcs_write_buffer(dsi, bl_cmd, sizeof(bl_cmd));
		}
		if (ret != -ETIMEDOUT)
			break;
		msleep(20);
	}
	dsi->mode_flags = mode_flags;
	return ret;
}

static int samsung_m2391_bl_update_status(struct backlight_device *bl)
{
	struct mipi_dsi_device *dsi = bl_get_data(bl);
	struct samsung_m2391 *ctx = mipi_dsi_get_drvdata(dsi);
	u16 brightness = backlight_get_brightness(bl);

	if (!READ_ONCE(ctx->panel_enabled))
		return 0;

	if (brightness > 0 && brightness < SAMSUNG_M2391_BL_MIN_BRIGHTNESS)
		brightness = SAMSUNG_M2391_BL_MIN_BRIGHTNESS;

	return samsung_m2391_bl_write(dsi, brightness);
}

static const struct backlight_ops samsung_m2391_bl_ops = {
	.update_status = samsung_m2391_bl_update_status,
};

static void samsung_m2391_reset(struct samsung_m2391 *ctx)
{
	/* stock reset-sequence = <1 10 0 10 1 10> (GPIO_ACTIVE_LOW) */
	gpiod_set_value_cansleep(ctx->reset_gpio, 0);
	msleep(10);
	gpiod_set_value_cansleep(ctx->reset_gpio, 1);
	msleep(10);
	gpiod_set_value_cansleep(ctx->reset_gpio, 0);
	msleep(10);
}

static int samsung_m2391_prepare(struct drm_panel *panel)
{
	struct samsung_m2391 *ctx = to_samsung_m2391(panel);
	int ret;

	ret = gpiod_direction_output(ctx->reset_gpio, 1);
	if (ret)
		return ret;
	usleep_range(2000, 3000);

	ret = regulator_enable(ctx->supplies[0].consumer);
	if (ret)
		return ret;
	msleep(5);

	ret = regulator_enable(ctx->supplies[1].consumer);
	if (ret)
		goto err_vddio;
	msleep(5);

	ret = regulator_enable(ctx->supplies[2].consumer);
	if (ret)
		goto err_vdd;
	msleep(10);

	samsung_m2391_reset(ctx);
	return 0;

err_vdd:
	regulator_disable(ctx->supplies[1].consumer);
err_vddio:
	regulator_disable(ctx->supplies[0].consumer);
	return ret;
}

static int samsung_m2391_enable(struct drm_panel *panel)
{
	struct samsung_m2391 *ctx = to_samsung_m2391(panel);
	struct mipi_dsi_device *dsi = ctx->dsi;
	struct drm_dsc_picture_parameter_set pps;
	unsigned long mode_flags = dsi->mode_flags;
	u16 brightness = ctx->panel.backlight ?
			 backlight_get_brightness(ctx->panel.backlight) :
			 SAMSUNG_M2391_BL_DEFAULT;
	int ret;

	dsi->mode_flags |= MIPI_DSI_MODE_LPM;

	drm_dsc_pps_payload_pack(&pps, &ctx->dsc);
	dev_info(&dsi->dev, "sending matched PPS %ux%u slice=%ux%u fl_bpg=%u nfl=%u sl_bpg=%u bpp=%u\n",
		 ctx->dsc.pic_width, ctx->dsc.pic_height,
		 ctx->dsc.slice_width, ctx->dsc.slice_height,
		 ctx->dsc.first_line_bpg_offset, ctx->dsc.nfl_bpg_offset,
		 ctx->dsc.slice_bpg_offset, ctx->dsc.bits_per_pixel >> 4);
	ret = mipi_dsi_picture_parameter_set(dsi, &pps);
	if (ret < 0) {
		dev_err(&dsi->dev, "failed to send initial PPS: %d\n", ret);
		goto out;
	}

	ret = samsung_m2391_send_cmds(dsi, samsung_m2391_on_cmds,
				      ARRAY_SIZE(samsung_m2391_on_cmds));
	if (ret < 0)
		goto out;

	ret = mipi_dsi_picture_parameter_set(dsi, &pps);
	if (ret < 0) {
		dev_err(&dsi->dev, "failed to send late PPS: %d\n", ret);
		goto out;
	}

	WRITE_ONCE(ctx->panel_enabled, true);
	msleep(20);

	if (brightness < SAMSUNG_M2391_BL_MIN_BRIGHTNESS)
		brightness = SAMSUNG_M2391_BL_DEFAULT;
	samsung_m2391_bl_write(dsi, brightness);
	{
		u8 pm = 0, id = 0;
		int r1 = mipi_dsi_dcs_read(dsi, 0x0a, &pm, 1);
		int r2 = mipi_dsi_dcs_read(dsi, 0x04, &id, 1);
		dev_info(&dsi->dev, "E6 enabled! bl=%u 0x0a=(%d)0x%02x 0x04=(%d)0x%02x\n",
			 brightness, r1, pm, r2, id);
	}

out:
	dsi->mode_flags = mode_flags;
	return ret;
}

static int samsung_m2391_disable(struct drm_panel *panel)
{
	struct samsung_m2391 *ctx = to_samsung_m2391(panel);
	struct mipi_dsi_device *dsi = ctx->dsi;
	unsigned long mode_flags = dsi->mode_flags;

	WRITE_ONCE(ctx->panel_enabled, false);
	dsi->mode_flags |= MIPI_DSI_MODE_LPM;
	samsung_m2391_send_cmds(dsi, samsung_m2391_off_cmds,
				ARRAY_SIZE(samsung_m2391_off_cmds));
	dsi->mode_flags = mode_flags;
	return 0;
}

static int samsung_m2391_unprepare(struct drm_panel *panel)
{
	struct samsung_m2391 *ctx = to_samsung_m2391(panel);

	gpiod_set_value_cansleep(ctx->reset_gpio, 1);
	msleep(5);
	regulator_disable(ctx->supplies[2].consumer);
	regulator_disable(ctx->supplies[1].consumer);
	regulator_disable(ctx->supplies[0].consumer);
	return 0;
}

static const struct drm_display_mode samsung_m2391_mode_1080p120 = {
	.clock = (1080 + 100 + 8 + 20) * (2400 + 80 + 8 + 12) * 120 / 1000,
	.hdisplay = 1080,
	.hsync_start = 1080 + 100,
	.hsync_end = 1080 + 100 + 8,
	.htotal = 1080 + 100 + 8 + 20,
	.vdisplay = 2400,
	.vsync_start = 2400 + 80,
	.vsync_end = 2400 + 80 + 8,
	.vtotal = 2400 + 80 + 8 + 12,
	.width_mm = 71,
	.height_mm = 158,
	.type = DRM_MODE_TYPE_DRIVER | DRM_MODE_TYPE_PREFERRED,
};

static int samsung_m2391_get_modes(struct drm_panel *panel,
				   struct drm_connector *connector)
{
	struct drm_display_mode *mode;

	connector->display_info.width_mm = 71;
	connector->display_info.height_mm = 158;

	mode = drm_mode_duplicate(connector->dev, &samsung_m2391_mode_1080p120);
	if (!mode)
		return -ENOMEM;

	drm_mode_set_name(mode);
	drm_mode_probed_add(connector, mode);
	return 1;
}

static const struct drm_panel_funcs samsung_m2391_panel_funcs = {
	.prepare = samsung_m2391_prepare,
	.enable = samsung_m2391_enable,
	.disable = samsung_m2391_disable,
	.unprepare = samsung_m2391_unprepare,
	.get_modes = samsung_m2391_get_modes,
};

static int samsung_m2391_probe(struct mipi_dsi_device *dsi)
{
	struct device *dev = &dsi->dev;
	struct samsung_m2391 *ctx;
	const struct backlight_properties bl_props = {
		.type = BACKLIGHT_RAW,
		.brightness = SAMSUNG_M2391_BL_DEFAULT,
		.max_brightness = SAMSUNG_M2391_BL_MAX_BRIGHTNESS,
	};
	int ret;

	ctx = devm_drm_panel_alloc(dev, struct samsung_m2391, panel,
				   &samsung_m2391_panel_funcs,
				   DRM_MODE_CONNECTOR_DSI);
	if (IS_ERR(ctx))
		return PTR_ERR(ctx);

	ret = devm_regulator_bulk_get_const(dev,
					    ARRAY_SIZE(samsung_m2391_supplies),
					    samsung_m2391_supplies,
					    &ctx->supplies);
	if (ret < 0)
		return ret;

	ctx->reset_gpio = devm_gpiod_get(dev, "reset", GPIOD_ASIS);
	if (IS_ERR(ctx->reset_gpio))
		return dev_err_probe(dev, PTR_ERR(ctx->reset_gpio),
				     "Failed to get reset-gpios\n");

	ctx->dsi = dsi;
	mipi_dsi_set_drvdata(dsi, ctx);

	dsi->lanes = 4;
	dsi->format = MIPI_DSI_FMT_RGB888;
	dsi->mode_flags = MIPI_DSI_MODE_NO_EOT_PACKET |
			  MIPI_DSI_CLOCK_NON_CONTINUOUS |
			  MIPI_DSI_MODE_DSC_ALL_SLICES_IN_PKT;
	dsi->hs_rate = 836000000;

	ctx->panel.prepare_prev_first = true;
	ctx->panel.backlight = devm_backlight_device_register(dev, dev_name(dev),
							      dev, dsi,
							      &samsung_m2391_bl_ops,
							      &bl_props);
	if (IS_ERR(ctx->panel.backlight))
		return dev_err_probe(dev, PTR_ERR(ctx->panel.backlight),
				     "Failed to create backlight\n");

	drm_panel_add(&ctx->panel);

	dsi->dsc = &ctx->dsc;
	ctx->dsc.dsc_version_major = 1;
	ctx->dsc.dsc_version_minor = 1;
	ctx->dsc.slice_height = 80;
	ctx->dsc.slice_width = 540;
	ctx->dsc.slice_count = 2;
	ctx->dsc.bits_per_component = 8;
	ctx->dsc.bits_per_pixel = 8 << 4;
	ctx->dsc.block_pred_enable = true;

	ret = mipi_dsi_attach(dsi);
	if (ret < 0) {
		drm_panel_remove(&ctx->panel);
		return dev_err_probe(dev, ret, "Failed to attach to DSI host\n");
	}

	dev_info(dev, "Meizu 20 Pro Samsung E6 AMOLED panel registered (1080x2400@120Hz DSC)\n");
	return 0;
}

static void samsung_m2391_remove(struct mipi_dsi_device *dsi)
{
	struct samsung_m2391 *ctx = mipi_dsi_get_drvdata(dsi);

	mipi_dsi_detach(dsi);
	drm_panel_remove(&ctx->panel);
}

static const struct of_device_id samsung_m2391_of_match[] = {
	{ .compatible = "samsung,meizu20pro-amoled-fhd" },
	{ /* sentinel */ }
};
MODULE_DEVICE_TABLE(of, samsung_m2391_of_match);

static struct mipi_dsi_driver samsung_m2391_driver = {
	.probe = samsung_m2391_probe,
	.remove = samsung_m2391_remove,
	.driver = {
		.name = "panel-samsung-meizu20pro",
		.of_match_table = samsung_m2391_of_match,
	},
};
module_mipi_dsi_driver(samsung_m2391_driver);

MODULE_AUTHOR("M2391 Linux Port");
MODULE_DESCRIPTION("Samsung E6 AMOLED CMD DSC panel driver for Meizu 20 Pro");
MODULE_LICENSE("GPL");
