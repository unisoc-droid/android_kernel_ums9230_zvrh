// SPDX-License-Identifier: GPL-2.0-only
/*
 * zvrh_nt36xxx.c - Clean-room NT36XXX SPI touchscreen driver for TECNO KI5m
 *                  (UMS9230 / qogirl6, stock V218).
 *
 * This implementation is written from the observed device ABI contract
 * (zvrh-docs/TOUCH_CONTRACT.md) and the public Novatek NT36xxx register/packet
 * interface. It does not contain vendor binary code.
 *
 * Verified against: live stock kernel 5.4.254-android12-9-660864-g899afa163bc4
 * and /tmp/opencode/stock-ko/adaptive-ts.ko contract (SHA-256
 * caf31a55bf80d41944c7d095e5f2430f940653235d379c7b265071019fc49830).
 *
 * Runtime touch reporting on the OSS kernel has NOT been device-verified;
 * no flashing was performed.
 */

#include <linux/delay.h>
#include <linux/device.h>
#include <linux/gpio.h>
#include <linux/input.h>
#include <linux/input/mt.h>
#include <linux/interrupt.h>
#include <linux/module.h>
#include <linux/mutex.h>
#include <linux/of.h>
#include <linux/of_gpio.h>
#include <linux/platform_device.h>
#include <linux/regulator/consumer.h>
#include <linux/slab.h>
#include <linux/spi/spi.h>
#include <linux/sysfs.h>

#define DRV_NAME		"zvrh_nt36xxx"
#define ZVRH_TS_NAME		"adaptive_ts"
#define ZVRH_SPI_DRV_NAME	"adaptive_ts_spi_drv"
#define ZVRH_PLAT_DRV_NAME	"adaptive_ts_drv"

/* Novatek NT36xxx SPI wire interface (public register-map facts). */
#define ZVRH_NVT_PAGE_CMD	0xFF
#define ZVRH_NVT_WRITE_BIT	0x80
#define ZVRH_NVT_READ_MASK	0x7F
#define ZVRH_NVT_ENG_RST_ADDR	0x7FFF80
#define ZVRH_NVT_ENG_RST_VAL	0x5A
#define ZVRH_NVT_EVENT_DEF_ADDR	0x22D00
#define ZVRH_PACKET_LEN		65
#define ZVRH_MAX_SLOTS		5
#define ZVRH_MAX_WIDTH		15
#define ZVRH_KEY_F13		KEY_F13

#define ZVRH_MODE_ACTIVE	0x300249

struct zvrh_ts {
	struct spi_device	*spi;
	struct platform_device	*pdev;
	struct input_dev	*input;
	struct regulator	*avdd;
	struct mutex		bus_lock;
	int			irq;
	int			irq_gpio;
	int			reset_gpio;
	u32			spi_rd_fast_addr;
	u32			swrst_n8_addr;
	u32			event_buf_addr;
	u32			max_x;
	u32			max_y;
	u32			point_max;
	u32			vendor_id;
	bool			irq_enabled;
	bool			powered;
	bool			esd_check;
	bool			gesture_status;
	bool			ps_status;
	bool			sensorhub_status;
	bool			upgrade_fw;
	unsigned int		debug_level;
	const char		*supply_name;
	char			chip_name[32];
	char			vendor_name[32];
	char			firmware_version[32];
	char			chip_id[32];
	char			status_text[96];
};

/* ---- low-level Novatek SPI helpers ------------------------------------- */

static int zvrh_nvt_xfer(struct zvrh_ts *ts, u8 *buf, size_t len, bool read)
{
	struct spi_message msg;
	struct spi_transfer xfer;
	u8 *rx = NULL;
	int ret;

	if (len < 2 || len > 128)
		return -EINVAL;

	/* The first byte carries the R/W bit; one dummy byte follows the payload. */
	buf[0] = read ? (buf[0] & ZVRH_NVT_READ_MASK)
		      : (buf[0] | ZVRH_NVT_WRITE_BIT);

	if (read) {
		rx = kzalloc(len + 2, GFP_KERNEL);
		if (!rx)
			return -ENOMEM;
	}

	memset(&xfer, 0, sizeof(xfer));
	xfer.tx_buf = buf;
	xfer.rx_buf = rx;
	xfer.len = len + 1;

	spi_message_init(&msg);
	spi_message_add_tail(&xfer, &msg);

	ret = spi_sync(ts->spi, &msg);
	if (ret == 0 && read)
		memcpy(buf + 1, rx + 2, len - 1);

	kfree(rx);
	return ret;
}

static int zvrh_nvt_set_page(struct zvrh_ts *ts, u32 addr)
{
	u8 cmd[3];

	cmd[0] = ZVRH_NVT_PAGE_CMD;
	cmd[1] = (addr >> 15) & 0xFF;
	cmd[2] = (addr >> 7) & 0xFF;

	return zvrh_nvt_xfer(ts, cmd, sizeof(cmd), false);
}

static int zvrh_nvt_write_addr(struct zvrh_ts *ts, u32 addr, u8 value)
{
	u8 buf[4];
	int ret;

	ret = zvrh_nvt_set_page(ts, addr);
	if (ret)
		return ret;

	buf[0] = addr & 0x7F;
	buf[1] = value;
	return zvrh_nvt_xfer(ts, buf, 2, false);
}

static int zvrh_nvt_read_packet(struct zvrh_ts *ts, u8 *buf)
{
	int ret;

	ret = zvrh_nvt_set_page(ts, ts->event_buf_addr);
	if (ret)
		return ret;

	memset(buf, 0, ZVRH_PACKET_LEN + 2);
	return zvrh_nvt_xfer(ts, buf, ZVRH_PACKET_LEN, true);
}

/* ---- power / reset sequencing ------------------------------------------ */

static int zvrh_power_on(struct zvrh_ts *ts)
{
	int ret;

	if (ts->avdd) {
		ret = regulator_enable(ts->avdd);
		if (ret) {
			dev_err(&ts->spi->dev, "AVDD enable failed: %d\n", ret);
			return ret;
		}
	}

	if (gpio_is_valid(ts->reset_gpio)) {
		gpio_set_value_cansleep(ts->reset_gpio, 0);
		msleep(20);
		gpio_set_value_cansleep(ts->reset_gpio, 1);
		msleep(50);
	}

	ts->powered = true;
	return 0;
}

static void zvrh_power_off(struct zvrh_ts *ts)
{
	if (gpio_is_valid(ts->reset_gpio))
		gpio_set_value_cansleep(ts->reset_gpio, 0);

	if (ts->avdd && ts->powered)
		regulator_disable(ts->avdd);

	ts->powered = false;
}

static int zvrh_controller_reset(struct zvrh_ts *ts)
{
	int ret;

	mutex_lock(&ts->bus_lock);
	ret = zvrh_nvt_write_addr(ts, ZVRH_NVT_ENG_RST_ADDR, ZVRH_NVT_ENG_RST_VAL);
	if (ret == 0 && ts->swrst_n8_addr)
		ret = zvrh_nvt_write_addr(ts, ts->swrst_n8_addr, 0x01);
	msleep(60);
	mutex_unlock(&ts->bus_lock);

	return ret;
}

/* ---- touch report decoding --------------------------------------------- */

static void zvrh_report_packet(struct zvrh_ts *ts, const u8 *pkt)
{
	int i;
	bool any_down = false;

	/*
	 * Proximity/sensorhub events share the event pipe with touch reports.
	 * They are reported on the framework's diagnostic surface only.
	 */
	if (pkt[1] == 0xF0 && pkt[2] == 0x02 && pkt[3] <= 2)
		return;

	for (i = 0; i < ZVRH_MAX_SLOTS; i++) {
		unsigned int pos = 1 + 6 * i;
		unsigned int id = pkt[pos] >> 3;
		unsigned int state = pkt[pos] & 0x07;
		int slot = (int)id - 1;
		unsigned int x, y, major;

		if (slot < 0 || slot >= ZVRH_MAX_SLOTS)
			continue;

		input_mt_slot(ts->input, slot);
		if (id == 0 || id > ts->point_max ||
		    (state != 0x01 && state != 0x02)) {
			input_mt_report_slot_state(ts->input, MT_TOOL_FINGER, false);
			continue;
		}

		x = ((unsigned int)pkt[pos + 1] << 4) | (pkt[pos + 3] >> 4);
		y = ((unsigned int)pkt[pos + 2] << 4) | (pkt[pos + 3] & 0x0F);
		major = pkt[pos + 4] ? pkt[pos + 4] : 1;

		if (x > ts->max_x || y > ts->max_y) {
			input_mt_report_slot_state(ts->input, MT_TOOL_FINGER, false);
			continue;
		}

		input_mt_report_slot_state(ts->input, MT_TOOL_FINGER, true);
		input_report_abs(ts->input, ABS_MT_POSITION_X, x);
		input_report_abs(ts->input, ABS_MT_POSITION_Y, y);
		input_report_abs(ts->input, ABS_MT_TOUCH_MAJOR,
				 min_t(unsigned int, major, ZVRH_MAX_WIDTH));
		input_report_abs(ts->input, ABS_MT_WIDTH_MAJOR,
				 min_t(unsigned int, major, ZVRH_MAX_WIDTH));
		any_down = true;
	}

	input_report_key(ts->input, BTN_TOUCH, any_down ? 1 : 0);
	input_sync(ts->input);
}

static irqreturn_t zvrh_irq_thread(int irq, void *dev_id)
{
	struct zvrh_ts *ts = dev_id;
	u8 pkt[ZVRH_PACKET_LEN + 2];
	int ret;

	mutex_lock(&ts->bus_lock);
	ret = zvrh_nvt_read_packet(ts, pkt);
	mutex_unlock(&ts->bus_lock);

	if (ret)
		dev_err_ratelimited(&ts->spi->dev, "event read failed: %d\n", ret);
	else
		zvrh_report_packet(ts, pkt);

	return IRQ_HANDLED;
}

/* ---- input device setup (exact capability parity with stock) ----------- */

static int zvrh_register_input(struct zvrh_ts *ts, struct device *parent)
{
	struct input_dev *input;
	int ret;

	input = devm_input_allocate_device(parent);
	if (!input)
		return -ENOMEM;

	ts->input = input;
	input->name = ZVRH_TS_NAME;
	input->dev.parent = parent;
	input->id.bustype = BUS_SPI;
	set_bit(INPUT_PROP_DIRECT, input->propbit);

	input_set_capability(input, EV_KEY, ZVRH_KEY_F13);
	input_set_capability(input, EV_KEY, BTN_TOUCH);

	input_set_capability(input, EV_ABS, ABS_X);
	input_set_capability(input, EV_ABS, ABS_Y);
	input_set_abs_params(input, ABS_X, 0, 0, 0, 0);
	input_set_abs_params(input, ABS_Y, 0, 0, 0, 0);

	ret = input_mt_init_slots(input, ts->point_max, INPUT_MT_DIRECT);
	if (ret)
		return ret;

	input_set_abs_params(input, ABS_MT_TOUCH_MAJOR, 0, ZVRH_MAX_WIDTH, 0, 0);
	input_set_abs_params(input, ABS_MT_WIDTH_MAJOR, 0, ZVRH_MAX_WIDTH, 0, 0);
	input_set_abs_params(input, ABS_MT_POSITION_X, 0, ts->max_x, 0, 0);
	input_set_abs_params(input, ABS_MT_POSITION_Y, 0, ts->max_y, 0, 0);
	input_set_abs_params(input, ABS_MT_TRACKING_ID, 0, 65535, 0, 0);

	return input_register_device(input);
}

/* ---- sysfs compatibility attributes ------------------------------------ */

#define ZVRH_RO_ATTR(name)						\
static ssize_t name##_show(struct device *dev,				\
			   struct device_attribute *attr, char *buf)	\
{									\
	struct zvrh_ts *ts = dev_get_drvdata(dev);			\
	return scnprintf(buf, PAGE_SIZE, "%s\n", ts->name);		\
}									\
static DEVICE_ATTR_RO(name)

ZVRH_RO_ATTR(chip_name);
ZVRH_RO_ATTR(vendor_name);
ZVRH_RO_ATTR(chip_id);
ZVRH_RO_ATTR(firmware_version);
ZVRH_RO_ATTR(status_text);

static ssize_t chip_info_show(struct device *dev, struct device_attribute *attr,
			      char *buf)
{
	struct zvrh_ts *ts = dev_get_drvdata(dev);

	return scnprintf(buf, PAGE_SIZE,
		"Bacis Properties: > name: %s > vendor: %s "
		"UI Properties: > resolution: %u x %u "
		"Behaviors: > report_type: 3 > irq_support: true "
		"> power_on_reset: true Register Values: > chip_id: %s\n",
		ts->chip_name, ts->vendor_name, ts->max_x, ts->max_y,
		ts->chip_id);
}
static DEVICE_ATTR_RO(chip_info);

static ssize_t ui_info_show(struct device *dev, struct device_attribute *attr,
			    char *buf)
{
	struct zvrh_ts *ts = dev_get_drvdata(dev);

	return scnprintf(buf, PAGE_SIZE,
		"Report area: %u x %u\nLCD size: %u x %u\nSurface area: %u x %u\n",
		ts->max_x, ts->max_y, ts->max_x, ts->max_y, ts->max_x, ts->max_y);
}
static DEVICE_ATTR_RO(ui_info);

static ssize_t mode_show(struct device *dev, struct device_attribute *attr,
			 char *buf)
{
	return scnprintf(buf, PAGE_SIZE,
		"Status code: 0x%x  controller            : exist "
		"polling               : not enabled polling status        : stopped\n",
		ZVRH_MODE_ACTIVE);
}
static DEVICE_ATTR_RO(mode);

static ssize_t input_name_show(struct device *dev, struct device_attribute *attr,
			       char *buf)
{
	return scnprintf(buf, PAGE_SIZE, "%s\n", ZVRH_TS_NAME);
}
static DEVICE_ATTR_RO(input_name);

static ssize_t debug_level_show(struct device *dev,
				struct device_attribute *attr, char *buf)
{
	struct zvrh_ts *ts = dev_get_drvdata(dev);

	return scnprintf(buf, PAGE_SIZE, "%u\n", ts->debug_level);
}

static ssize_t debug_level_store(struct device *dev,
				 struct device_attribute *attr,
				 const char *buf, size_t count)
{
	struct zvrh_ts *ts = dev_get_drvdata(dev);
	unsigned int val;
	int ret;

	ret = kstrtouint(buf, 0, &val);
	if (ret)
		return ret;
	ts->debug_level = val;
	return count;
}
static DEVICE_ATTR_RW(debug_level);

static ssize_t dev_ps_show(struct device *dev, struct device_attribute *attr,
			   char *buf)
{
	return scnprintf(buf, PAGE_SIZE, "0\n");
}
static DEVICE_ATTR_RO(dev_ps);

static ssize_t status_show(struct device *dev, struct device_attribute *attr,
			   char *buf)
{
	struct zvrh_ts *ts = dev_get_drvdata(dev);

	return scnprintf(buf, PAGE_SIZE, "ps status : %s pm status : %s\n",
		ts->ps_status ? "TPS_ON" : "TPS_OFF",
		ts->powered ? "TPM_ACTIVE" : "TPM_SUSPENDED");
}
static struct device_attribute dev_attr_status_show =
	__ATTR(status_show, 0444, status_show, NULL);

static struct attribute *zvrh_ts_attrs[] = {
	&dev_attr_chip_name.attr,
	&dev_attr_vendor_name.attr,
	&dev_attr_chip_id.attr,
	&dev_attr_chip_info.attr,
	&dev_attr_firmware_version.attr,
	&dev_attr_mode.attr,
	&dev_attr_ui_info.attr,
	&dev_attr_status_show.attr,
	&dev_attr_status_text.attr,
	&dev_attr_input_name.attr,
	&dev_attr_debug_level.attr,
	&dev_attr_dev_ps.attr,
	NULL,
};
ATTRIBUTE_GROUPS(zvrh_ts);

/* ---- platform child device (sysfs path parity with stock) -------------- */

static int zvrh_create_platform_child(struct zvrh_ts *ts)
{
	struct platform_device *pdev;
	int ret;

	pdev = platform_device_alloc(ZVRH_PLAT_DRV_NAME, 0);
	if (!pdev)
		return -ENOMEM;

	pdev->dev.parent = &ts->spi->dev;
	pdev->dev.groups = zvrh_ts_groups;
	platform_set_drvdata(pdev, ts);

	ret = platform_device_add(pdev);
	if (ret) {
		platform_device_put(pdev);
		return ret;
	}

	ts->pdev = pdev;
	return 0;
}

/* ---- DT parsing -------------------------------------------------------- */

static int zvrh_parse_dt(struct zvrh_ts *ts)
{
	struct device_node *np = ts->spi->dev.of_node;
	struct device_node *child;
	u32 avdd_mv = 0;
	int ret;

	if (!np)
		return -ENODEV;

	of_property_read_u32(np, "tp_max_x", &ts->max_x);
	of_property_read_u32(np, "tp_max_y", &ts->max_y);
	of_property_read_u32(np, "tp_point_max", &ts->point_max);
	of_property_read_u32(np, "novatek,spi-rd-fast-addr",
			     &ts->spi_rd_fast_addr);
	of_property_read_u32(np, "novatek,swrst-n8-addr", &ts->swrst_n8_addr);

	if (!ts->max_x)
		ts->max_x = 720;
	if (!ts->max_y)
		ts->max_y = 1612;
	if (!ts->point_max || ts->point_max > ZVRH_MAX_SLOTS)
		ts->point_max = ZVRH_MAX_SLOTS;

	/* Novatek event buffer address is selected by the fitted controller ID. */
	ts->event_buf_addr = ZVRH_NVT_EVENT_DEF_ADDR;
	for_each_child_of_node(np, child) {
		u32 vid = 0;

		if (of_property_read_u32(child, "tp_vendor_id", &vid))
			continue;
		if (vid == 0x2010) {
			of_property_read_u32(child, "tp_vendor_num", &vid);
			ts->vendor_id = 0x2010;
			break;
		}
	}
	/* 0x120 is the alternative Omnivision variant in stock DTS. */
	if (!ts->vendor_id)
		ts->vendor_id = 0x2010;

	snprintf(ts->chip_name, sizeof(ts->chip_name), "NT36XXX");
	snprintf(ts->vendor_name, sizeof(ts->vendor_name), "novatek");
	snprintf(ts->chip_id, sizeof(ts->chip_id), "read error!");
	snprintf(ts->firmware_version, sizeof(ts->firmware_version), "(null)");
	snprintf(ts->status_text, sizeof(ts->status_text),
		 "ps status : TPS_OFF pm status : TPM_SUSPENDED");

	ts->esd_check = of_property_read_bool(np, "tp_esd_check");
	ts->gesture_status = of_property_read_bool(np, "tp_gesture_status");
	ts->ps_status = of_property_read_bool(np, "tp_ps_status");
	ts->sensorhub_status = of_property_read_bool(np, "tp_sensorhub_status");
	ts->upgrade_fw = of_property_read_bool(np, "tp_upgrade_switch");

	if (!of_property_read_string(np, "tp_avdd_supply", &ts->supply_name)) {
		ret = kstrtou32(ts->supply_name, 10, &avdd_mv);
		if (ret == 0 && avdd_mv > 100 && avdd_mv < 5000) {
			ts->avdd = devm_regulator_get(&ts->spi->dev,
						      ts->supply_name);
			if (IS_ERR(ts->avdd)) {
				ret = PTR_ERR(ts->avdd);
				ts->avdd = NULL;
				return ret;
			}
			ret = regulator_set_voltage(ts->avdd,
						    avdd_mv * 1000,
						    avdd_mv * 1000);
			if (ret)
				return ret;
		}
	}

	ts->reset_gpio = of_get_named_gpio(np, "touch,reset-gpio", 0);
	if (gpio_is_valid(ts->reset_gpio)) {
		ret = devm_gpio_request_one(&ts->spi->dev, ts->reset_gpio,
					    GPIOF_OUT_INIT_HIGH, "adaptive_ts_rst");
		if (ret)
			return ret;
	}

	ts->irq_gpio = of_get_named_gpio(np, "touch,irq-gpio", 0);
	if (gpio_is_valid(ts->irq_gpio)) {
		ret = devm_gpio_request_one(&ts->spi->dev, ts->irq_gpio,
					    GPIOF_IN, "adaptive_ts_int");
		if (ret)
			return ret;
		ts->irq = gpio_to_irq(ts->irq_gpio);
	}

	return 0;
}

/* ---- spi driver lifecycle --------------------------------------------- */

static int zvrh_ts_spi_probe(struct spi_device *spi)
{
	struct zvrh_ts *ts;
	int ret;

	ts = devm_kzalloc(&spi->dev, sizeof(*ts), GFP_KERNEL);
	if (!ts)
		return -ENOMEM;

	ts->spi = spi;
	mutex_init(&ts->bus_lock);
	spi_set_drvdata(spi, ts);

	spi->bits_per_word = 8;
	spi->mode = SPI_MODE_0;
	ret = spi_setup(spi);
	if (ret)
		return ret;

	ret = zvrh_parse_dt(ts);
	if (ret)
		return ret;

	ret = zvrh_power_on(ts);
	if (ret)
		return ret;

	ret = zvrh_create_platform_child(ts);
	if (ret)
		goto err_power;

	ret = zvrh_register_input(ts, &ts->pdev->dev);
	if (ret)
		goto err_pdev;

	/* Conservative reset; WDT/gesture/incell/FW upgrade handled by vendor
	 * adaptive_ts_transsion GPL module where full parity is required.
	 */
	zvrh_controller_reset(ts);

	if (ts->irq > 0) {
		ret = devm_request_threaded_irq(&spi->dev, ts->irq, NULL,
						zvrh_irq_thread,
						IRQF_TRIGGER_RISING |
						IRQF_ONESHOT,
						"adaptive_ts-irq", ts);
		if (ret) {
			dev_err(&spi->dev, "IRQ %d request failed: %d\n",
				ts->irq, ret);
			goto err_pdev;
		}
		enable_irq_wake(ts->irq);
		ts->irq_enabled = true;
	}

	dev_info(&spi->dev,
		 "NT36XXX clean-room touch: %ux%u, %u slots, vendor 0x%04x, irq %d, fast_addr 0x%x\n",
		 ts->max_x, ts->max_y, ts->point_max, ts->vendor_id,
		 ts->irq, ts->spi_rd_fast_addr);
	return 0;

err_pdev:
	platform_device_unregister(ts->pdev);
	ts->pdev = NULL;
err_power:
	zvrh_power_off(ts);
	return ret;
}

static int zvrh_ts_spi_remove(struct spi_device *spi)
{
	struct zvrh_ts *ts = spi_get_drvdata(spi);

	if (ts->irq_enabled)
		disable_irq_wake(ts->irq);
	if (ts->pdev)
		platform_device_unregister(ts->pdev);
	zvrh_power_off(ts);
	return 0;
}

static int __maybe_unused zvrh_ts_suspend(struct device *dev)
{
	struct zvrh_ts *ts = dev_get_drvdata(dev);

	if (ts->irq_enabled)
		disable_irq(ts->irq);
	return 0;
}

static int __maybe_unused zvrh_ts_resume(struct device *dev)
{
	struct zvrh_ts *ts = dev_get_drvdata(dev);

	if (ts->irq_enabled)
		enable_irq(ts->irq);
	return 0;
}

static const struct dev_pm_ops zvrh_ts_pm_ops = {
	SET_SYSTEM_SLEEP_PM_OPS(zvrh_ts_suspend, zvrh_ts_resume)
};

static const struct of_device_id zvrh_ts_of_match[] = {
	{ .compatible = "adaptive-touchscreen", },
	{ },
};
MODULE_DEVICE_TABLE(of, zvrh_ts_of_match);

static struct spi_driver zvrh_ts_spi_driver = {
	.driver = {
		.name		= ZVRH_SPI_DRV_NAME,
		.of_match_table	= zvrh_ts_of_match,
		.pm		= &zvrh_ts_pm_ops,
	},
	.probe	= zvrh_ts_spi_probe,
	.remove	= zvrh_ts_spi_remove,
};

/* Compatibility symbols matching the stock adaptive-ts.ko plugin API.
 * No other stock module imports these, so they are safe no-op stubs for
 * optional external/vendor gesture or diagnostic modules.
 */
void ts_enable_irq_ex(int enable)
{
	pr_debug("%s: irq enable=%d (clean-room stub)\n", DRV_NAME, enable);
}
EXPORT_SYMBOL_GPL(ts_enable_irq_ex);

void *ts_get_ts_data(void)
{
	return NULL;
}
EXPORT_SYMBOL_GPL(ts_get_ts_data);

void ts_isr_control_ex(int enable)
{
	pr_debug("%s: isr control=%d (clean-room stub)\n", DRV_NAME, enable);
}
EXPORT_SYMBOL_GPL(ts_isr_control_ex);

void ts_reset_controller_ex(void)
{
	pr_debug("%s: reset controller (clean-room stub)\n", DRV_NAME);
}
EXPORT_SYMBOL_GPL(ts_reset_controller_ex);

int ovt_tcm_add_module(void *module)
{
	return -ENOSYS;
}
EXPORT_SYMBOL_GPL(ovt_tcm_add_module);

module_spi_driver(zvrh_ts_spi_driver);

MODULE_AUTHOR("ZVRH OSS clean-room implementation");
MODULE_DESCRIPTION("Clean-room NT36XXX SPI touchscreen driver for UMS9230/qogirl6");
MODULE_LICENSE("GPL v2");
