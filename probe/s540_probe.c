// SPDX-License-Identifier: GPL-2.0
/*
 * Temporary read-only probe for the IdeaPad S540-14API (81NH), to find where
 * the fan speed can be read. Three files in /sys/kernel/debug/s540_probe:
 *   mmio  the 4 KiB controller window declared in the DSDT (region ECMM)
 *   regs  chip ID and PWM/tachometer registers through the firmware's own
 *         read method EC0.FANG, and the chip ID at the Super I/O ports
 *   ram   addresses 0x0000-0x0FFF through EC0.FANG
 * FANG stores the wanted address in the controller's address mailbox (ERIB).
 * Nothing else is written.
 */
#include <linux/acpi.h>
#include <linux/debugfs.h>
#include <linux/dmi.h>
#include <linux/io.h>
#include <linux/ioport.h>
#include <linux/module.h>
#include <linux/sched.h>
#include <linux/seq_file.h>

#define WIN_BASE 0xFF000800
#define WIN_SIZE 0x1000

static void __iomem *win;
static struct dentry *dir;

static int fang(u16 addr)
{
	union acpi_object arg = { .integer = { ACPI_TYPE_INTEGER, addr } };
	struct acpi_object_list args = { 1, &arg };
	unsigned long long v;

	if (ACPI_FAILURE(acpi_evaluate_integer(ec_get_handle(), "FANG", &args, &v)))
		return -EIO;
	return v & 0xff;
}

static void fang_dump(struct seq_file *m, unsigned int from, unsigned int len)
{
	unsigned int i;
	int v;

	for (i = from; i < from + len; i++) {
		if (i % 32 == 0 || i == from)
			seq_printf(m, "%s%04x:", i == from ? "" : "\n", i);
		v = fang(i);
		if (v < 0)
			seq_puts(m, " --");
		else
			seq_printf(m, " %02x", v);
		cond_resched();
	}
	seq_putc(m, '\n');
}

static int mmio_show(struct seq_file *m, void *p)
{
	unsigned int i;

	for (i = 0; i < WIN_SIZE; i++) {
		if (i % 32 == 0)
			seq_printf(m, "%s%04x:", i ? "\n" : "", i);
		seq_printf(m, " %02x", readb(win + i));
	}
	seq_putc(m, '\n');
	return 0;
}
DEFINE_SHOW_ATTRIBUTE(mmio);

static int regs_show(struct seq_file *m, void *p)
{
	static const u16 base[] = { 0x4E, 0x2E };
	unsigned int i;
	u8 a, b;

	for (i = 0; i < ARRAY_SIZE(base); i++) {
		if (!request_muxed_region(base[i], 2, "s540_probe")) {
			seq_printf(m, "sio %02x: busy\n", base[i]);
			continue;
		}
		outb(0x20, base[i]);
		a = inb(base[i] + 1);
		outb(0x21, base[i]);
		b = inb(base[i] + 1);
		release_region(base[i], 2);
		seq_printf(m, "sio %02x: %02x%02x\n", base[i], a, b);
	}
	fang_dump(m, 0x2000, 3);
	fang_dump(m, 0x1800, 0x50);
	return 0;
}
DEFINE_SHOW_ATTRIBUTE(regs);

static int ram_show(struct seq_file *m, void *p)
{
	fang_dump(m, 0, 0x1000);
	return 0;
}
DEFINE_SHOW_ATTRIBUTE(ram);

static const struct dmi_system_id probe_dmi[] = {
	{ .matches = { DMI_EXACT_MATCH(DMI_SYS_VENDOR, "LENOVO"),
		       DMI_EXACT_MATCH(DMI_PRODUCT_NAME, "81NH") } },
	{ }
};

static int __init probe_init(void)
{
	if (!dmi_check_system(probe_dmi) || !ec_get_handle())
		return -ENODEV;
	win = ioremap(WIN_BASE, WIN_SIZE);
	if (!win)
		return -ENOMEM;
	dir = debugfs_create_dir("s540_probe", NULL);
	debugfs_create_file("mmio", 0400, dir, NULL, &mmio_fops);
	debugfs_create_file("regs", 0400, dir, NULL, &regs_fops);
	debugfs_create_file("ram", 0400, dir, NULL, &ram_fops);
	return 0;
}

static void __exit probe_exit(void)
{
	debugfs_remove(dir);
	iounmap(win);
}

module_init(probe_init);
module_exit(probe_exit);
MODULE_DESCRIPTION("Temporary read-only probe for the IdeaPad S540-14API");
MODULE_LICENSE("GPL");
