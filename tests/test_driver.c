/* Runs the driver's own code against a simulated controller and, if given,
 * a recording made by tools/ec_scan.py. Run: sh tests/run.sh [data/ec_scan.csv] */
#include <assert.h>
#include <errno.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
typedef uint8_t u8; typedef uint16_t u16; typedef uint32_t u32; typedef int16_t s16;
typedef unsigned short umode_t;
#define ARRAY_SIZE(a) (sizeof(a) / sizeof((a)[0]))
#define __init
#define __exit
#define DEFINE_MUTEX(x) int x
#define mutex_lock(x) assert((*(x))++ == 0)
#define mutex_unlock(x) assert(--(*(x)) == 0)
#define HZ 1000
static unsigned long jiffies = 5000;
#define time_after(a, b) ((long)((b) - (a)) < 0)
#define pr_info printf
#define pr_warn printf
#define MODULE_DEVICE_TABLE(a, b)
#define MODULE_DESCRIPTION(x)
#define MODULE_LICENSE(x)
#define module_init(f) int run_init(void) { return f(); }
#define module_exit(f) void run_exit(void) { f(); }
struct device { int x; };
struct platform_device { struct device dev; };
static struct platform_device fake_pdev;
#define PLATFORM_DEVID_NONE -1
#define IS_ERR(p) (!(p))
#define PTR_ERR(p) (-ENOMEM)
#define platform_device_register_simple(...) (&fake_pdev)
#define platform_device_unregister(p) ((void)(p))
#define devm_hwmon_device_register_with_info(d, n, a, c, g) ((void)(c), (d))
enum hwmon_sensor_types { hwmon_fan, hwmon_power, hwmon_temp };
enum { HWMON_F_INPUT = 1, HWMON_F_LABEL = 2, HWMON_P_INPUT = 1, HWMON_P_LABEL = 2, HWMON_T_INPUT = 1, HWMON_T_LABEL = 2 };
struct hwmon_ops {
	umode_t (*is_visible)(const void *, enum hwmon_sensor_types, u32, int);
	int (*read)(struct device *, enum hwmon_sensor_types, u32, int, long *);
	int (*read_string)(struct device *, enum hwmon_sensor_types, u32, int, const char **);
};
struct hwmon_channel_info { int type; const u32 *config; };
#define HWMON_CHANNEL_INFO(t, ...) (&(const struct hwmon_channel_info){ hwmon_##t, (const u32[]){ __VA_ARGS__, 0 } })
struct hwmon_chip_info { const struct hwmon_ops *ops; const struct hwmon_channel_info * const *info; };
struct dmi_system_id { struct { int slot; const char *s; } matches[4]; };
enum { DMI_SYS_VENDOR, DMI_PRODUCT_NAME };
#define DMI_EXACT_MATCH(a, b) { a, b }
#define dmi_check_system(x) ((void)(x), 1)

static u8 win[0x200];
#define __iomem
#define BIT(n) (1u << (n))
static u8 readb(const void *p) { assert((u8 *)p >= win && (u8 *)p < win + sizeof win); return *(const u8 *)p; }
static void *ioremap(unsigned long b, unsigned long n) { assert(b == 0xFF000800 && n == sizeof win); return win; }
#define iounmap(p) ((void)(p))

#include "driver_body.h"


static int get(int t, int ch, long *v) { return s540_read(0, t, 0, ch, v); }
static void show(const char *name, double *s, int n, double ref)
{
	if (n) printf("%-9s n=%2d  fans %4.0f %4.0f RPM  system %4.1f W  charger %4.1f W  battery %4.1f W  kernel BAT1 %4.1f W\n",
		      name, n, s[0]/n, s[1]/n, s[2]/n/1e6, s[3]/n/1e6, s[4]/n/1e6, ref/n);
}
static void add(double *s)
{
	long v; for (int i = 0; i < 3; i++) { assert(!get(hwmon_temp, i, &v)); assert(v > 25000 && v < 60000); }
	 assert(!get(hwmon_fan, 0, &v)); s[0] += v; assert(!get(hwmon_fan, 1, &v)); s[1] += v;
	for (int i = 0; i < 3; i++) { assert(!get(hwmon_power, i, &v)); assert(v >= 0 && v < 100000000); s[2 + i] += v; }
}

int main(int argc, char **argv)
{
	long v; char line[8192], ph[32], last[32] = "";
	assert(run_init() == 0);
	#define W(a, x) (win[a] = (x) & 0xff, win[(a) + 1] = ((x) >> 8) & 0xff)
	W(0xc6, 16000); W(0xd0, -500); win[0x1d3] = 77;			/* battery: stale charger value ignored */
	assert(!get(hwmon_power, 0, &v) && v == 8000000); assert(!get(hwmon_power, 1, &v) && v == 0); assert(!get(hwmon_power, 2, &v) && v == 0);
	win[0xa3] = 0x80; win[0x1d3] = 40; W(0xd0, 500);		/* charger, charging */
	assert(!get(hwmon_power, 0, &v) && v == 32000000); assert(!get(hwmon_power, 2, &v) && v == 8000000);
	W(0xd0, -500); assert(!get(hwmon_power, 0, &v) && v == 48000000);	/* battery helps out */
	win[0xa3] = 0; W(0xd0, 500); assert(get(hwmon_power, 0, &v) == -ENODATA);	/* just unplugged */
	W(0xc6, 0xffff); assert(get(hwmon_power, 0, &v) == -ENODATA);
	win[0x104] = 0; assert(!get(hwmon_fan, 0, &v) && v == 0); win[0x104] = 48; assert(!get(hwmon_fan, 0, &v) && v == 4800);
	win[0x104] = 0xff; assert(get(hwmon_fan, 0, &v) == -ENODATA);

	win[0xb6] = 46; assert(!get(hwmon_temp, 0, &v) && v == 46000);
	win[0xb6] = 0xff; assert(get(hwmon_temp, 0, &v) == -ENODATA); win[0xb2] = 0; assert(get(hwmon_temp, 2, &v) == -ENODATA);

	for (int k = 1; k < argc; k++) {
		FILE *f = fopen(argv[k], "r"); double s[5] = {0}, ref = 0; int n = 0, on = 0; assert(f);
		printf("%s\n", argv[k]); last[0] = 0;
		int csv = strstr(argv[k], ".csv") != NULL; if (csv) assert(fgets(line, sizeof line, f));
		while (fgets(line, sizeof line, f)) {
			if (csv) {		/* controller registers 0x00-0xff, recorded without the fan part */
				int c = 0; double mw = 0; memset(win, 0, sizeof win);
				for (char *p = strtok(line, ",\n"); p; p = strtok(NULL, ",\n"), c++) {
					if (c == 1) strcpy(ph, p);
					if (c == 5) mw = atof(p);
					if (c >= 10) win[c - 10] = atoi(p);
				}
				if (strncmp(ph, "bat", 3)) continue;
				if (win[0xa3] & 0x80) continue;
				if (strcmp(ph, last)) { show(last, s, n, ref); strcpy(last, ph); memset(s, 0, sizeof s); ref = n = 0; }
				add(s); ref += mw / 1000; n++;
			} else if (sscanf(line, "### %31s %*d %15s", ph, line + 4096) == 2) {
				on = !strcmp(line + 4096, "mmio");
			} else if (on) {
				unsigned a, x; int o, m; if (sscanf(line, "%x:%n", &a, &o) != 1 || a >= sizeof win) continue;
				for (char *p = line + o; sscanf(p, " %x%n", &x, &m) == 1; p += m) win[a++] = x;
				if (a != sizeof win) continue;
				if (strcmp(ph, last)) { show(last, s, n, ref); strcpy(last, ph); memset(s, 0, sizeof s); ref = n = 0; }
				add(s); n++;
			}
		}
		show(last, s, n, ref); fclose(f);
	}
	run_exit(); puts("ALL TESTS PASSED");
	return 0;
}
