// SPDX-License-Identifier: GPL-2.0
/*
 * Read-only fan speed, power and temperature sensor for the Lenovo IdeaPad S540-14API (81NH).
 *
 * The embedded controller shows its state in memory at 0xFF000800 (ACPI DSDT
 * region \_SB.PCI0.LPC0.EC0.ECMM). The battery and temperature fields and the
 * charger flag are named in the DSDT. The fan and charger power offsets are undocumented; they
 * were found by recording the window at idle, under CPU load and cooling down.
 *
 * System power is what the whole laptop uses: the battery's output, or on the
 * charger the charger's output less what goes into the battery.
 *
 * This driver never writes to the controller.
 */
#include <linux/dmi.h>
#include <linux/err.h>
#include <linux/hwmon.h>
#include <linux/io.h>
#include <linux/module.h>
#include <linux/platform_device.h>

#define DRV_NAME	"s540_fan"
#define EC_BASE		0xFF000800
#define EC_SIZE		0x200

static const u16 fan_reg[] = { 0x104, 0x12b };	/* 100 RPM */
static const char * const fan_label[] = { "Fan 1", "Fan 2" };
#define FAN_MAX		100		/* 10000 RPM; more is not a speed */

#define FLAGS_REG	0xa3
#define FLAGS_AC	BIT(7)		/* DSDT ADPT */
#define BAT_MV_REG	0xc6		/* DSDT BPV0 */
#define BAT_MA_REG	0xd0		/* DSDT BPC0, signed, negative: discharging */
#define CHARGER_W_REG	0x1d3		/* W, drawn from the charger */

static const u16 temp_reg[] = { 0xb6, 0xb7, 0xb2 };	/* DSDT EST1-3, degrees C */
static const char * const temp_label[] = { "Inside 1", "Inside 2", "Inside 3" };
#define TEMP_MAX	125

enum { P_SYSTEM, P_CHARGER, P_BATTERY };
static const char * const power_label[] = {
	"System total", "From charger", "Into battery",
};

static void __iomem *ec;
static struct platform_device *pdev;

static int ec_read_word(u16 reg, u16 *val)
{
	u8 hi, lo, again;
	int tries = 5;

	/* The two bytes are not latched: retry if the high one moved. */
	do {
		hi = readb(ec + reg + 1);
		lo = readb(ec + reg);
		again = readb(ec + reg + 1);
	} while (hi != again && --tries);

	if (hi != again)
		return -EAGAIN;
	*val = hi << 8 | lo;
	return 0;
}

static int fan_get(int channel, long *val)
{
	u8 v = readb(ec + fan_reg[channel]);

	if (v > FAN_MAX)
		return -ENODATA;
	*val = v * 100;
	return 0;
}

static int temp_get(int channel, long *val)
{
	u8 v = readb(ec + temp_reg[channel]);

	if (!v || v > TEMP_MAX)
		return -ENODATA;
	*val = v * 1000;
	return 0;
}

static int power_get(int channel, long *val)
{
	bool ac = readb(ec + FLAGS_REG) & FLAGS_AC;
	long charger = 0, battery;		/* uW */
	u16 mv, ma;
	int ret;

	if (ac) {
		u8 w = readb(ec + CHARGER_W_REG);

		if (w == 0xff)
			return -ENODATA;
		charger = w * 1000000L;
	}
	if (channel == P_CHARGER) {
		*val = charger;
		return 0;
	}

	ret = ec_read_word(BAT_MV_REG, &mv);
	if (!ret)
		ret = ec_read_word(BAT_MA_REG, &ma);
	if (ret)
		return ret;
	if (mv < 5000 || mv > 25000)
		return -ENODATA;
	battery = (long)(s16)ma * mv;		/* positive: charging */

	if (channel == P_BATTERY) {
		*val = battery > 0 ? battery : 0;
		return 0;
	}

	/* Not positive for a moment after the charger is plugged or unplugged. */
	if (charger - battery <= 0)
		return -ENODATA;
	*val = charger - battery;
	return 0;
}

static umode_t s540_is_visible(const void *data, enum hwmon_sensor_types type,
			       u32 attr, int channel)
{
	return 0444;
}

static int s540_read(struct device *dev, enum hwmon_sensor_types type,
		     u32 attr, int channel, long *val)
{
	switch (type) {
	case hwmon_fan:
		return fan_get(channel, val);
	case hwmon_power:
		return power_get(channel, val);
	case hwmon_temp:
		return temp_get(channel, val);
	default:
		return -EOPNOTSUPP;
	}
}

static int s540_read_string(struct device *dev, enum hwmon_sensor_types type,
			    u32 attr, int channel, const char **str)
{
	switch (type) {
	case hwmon_fan:
		*str = fan_label[channel];
		return 0;
	case hwmon_power:
		*str = power_label[channel];
		return 0;
	case hwmon_temp:
		*str = temp_label[channel];
		return 0;
	default:
		return -EOPNOTSUPP;
	}
}

static const struct hwmon_ops s540_ops = {
	.is_visible = s540_is_visible,
	.read = s540_read,
	.read_string = s540_read_string,
};

static const struct hwmon_channel_info * const s540_info[] = {
	HWMON_CHANNEL_INFO(fan,
			   HWMON_F_INPUT | HWMON_F_LABEL,
			   HWMON_F_INPUT | HWMON_F_LABEL),
	HWMON_CHANNEL_INFO(power,
			   HWMON_P_INPUT | HWMON_P_LABEL,
			   HWMON_P_INPUT | HWMON_P_LABEL,
			   HWMON_P_INPUT | HWMON_P_LABEL),
	HWMON_CHANNEL_INFO(temp,
			   HWMON_T_INPUT | HWMON_T_LABEL,
			   HWMON_T_INPUT | HWMON_T_LABEL,
			   HWMON_T_INPUT | HWMON_T_LABEL),
	NULL
};

static const struct hwmon_chip_info s540_chip = {
	.ops = &s540_ops,
	.info = s540_info,
};

static const struct dmi_system_id s540_dmi[] = {
	{
		.matches = {
			DMI_EXACT_MATCH(DMI_SYS_VENDOR, "LENOVO"),
			DMI_EXACT_MATCH(DMI_PRODUCT_NAME, "81NH"),
		},
	},
	{ }
};
MODULE_DEVICE_TABLE(dmi, s540_dmi);

static int __init s540_fan_init(void)
{
	struct device *hwmon;
	int ret;

	if (!dmi_check_system(s540_dmi))
		return -ENODEV;

	/* ACPI uses this window too, so it is mapped but not claimed. */
	ec = ioremap(EC_BASE, EC_SIZE);
	if (!ec)
		return -ENOMEM;

	pdev = platform_device_register_simple(DRV_NAME, PLATFORM_DEVID_NONE,
					       NULL, 0);
	if (IS_ERR(pdev)) {
		ret = PTR_ERR(pdev);
		goto err_unmap;
	}

	hwmon = devm_hwmon_device_register_with_info(&pdev->dev, DRV_NAME, NULL,
						     &s540_chip, NULL);
	if (IS_ERR(hwmon)) {
		ret = PTR_ERR(hwmon);
		goto err_pdev;
	}
	return 0;

err_pdev:
	platform_device_unregister(pdev);
err_unmap:
	iounmap(ec);
	return ret;
}

static void __exit s540_fan_exit(void)
{
	platform_device_unregister(pdev);	/* also removes the hwmon device */
	iounmap(ec);
}

module_init(s540_fan_init);
module_exit(s540_fan_exit);

MODULE_DESCRIPTION("Lenovo IdeaPad S540-14API fan speed, power and temperature sensor (read-only)");
MODULE_LICENSE("GPL");
