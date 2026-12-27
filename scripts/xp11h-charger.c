// SPDX-License-Identifier: GPL-2.0-only
/*
 * Off-mode charging helper for the Seewo XP11H initramfs.
 *
 * When powered off with a charger / USB-C cable attached, the MT6771 boot
 * chain starts the kernel in charger boot mode (boot_reason=1).  Stock
 * Android/LK stays in its charging UI and, on a long press, continues booting
 * the real system without rebooting the SoC.  Our initramfs runs this helper
 * instead of switching straight to Ubuntu:
 *
 *   - draws the stock XP11H charging screen from scripts/charger-assets/
 *     lk_charge.png (logo.bin frame #2 from the stock Android 10 package: the
 *     green-lightning battery + bokeh + hourglass).  The 1920x1200 logical
 *     image is rotated 90 deg clockwise into /dev/fb0 (1200x1920 raw panel),
 *     matching Phoc's panel orientation (Right Side Up) so the tablet shows
 *     the landscape picture upright;
 *   - shows it for ~10 s after entering charger mode, then turns the panel
 *     off; a short press (<0.8 s) wakes it again for ~8 s;
 *   - holding the power key for ~1.5 s (or releasing after >=0.8 s) exits 0
 *     so the initramfs falls through to its normal RNDIS + switch_root path
 *     and boots Ubuntu directly (no reboot() syscall: raw reboot hangs on
 *     this DRM/fbdev setup);
 *   - removing the charger for 5 s powers the board off.
 *
 * Charging is handled by the kernel drivers (mt6370-charger / mt6358-gauge).
 *
 * Build: aarch64-linux-gnu-gcc -O2 -static -o xp11h-charger xp11h-charger.c
 */
#define _GNU_SOURCE
#include <errno.h>
#include <fcntl.h>
#include <linux/input.h>
#include <poll.h>
#include <stdarg.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>
#include <sys/reboot.h>
#include <sys/stat.h>
#include <sys/types.h>
#include <time.h>
#include <unistd.h>

#define CHARGER_ONLINE "/sys/class/power_supply/mt6370-charger/online"
#define BACKLIGHT_BRIGHTNESS "/sys/class/backlight/backlight/brightness"
#define BACKLIGHT_POWER "/sys/class/backlight/backlight/bl_power"
#define DPMS_PATH "/sys/class/drm/card0-DSI-1/dpms"
#define FB_DEV "/dev/fb0"
#define FB_VSIZE "/sys/class/graphics/fb0/virtual_size"
#define FB_STRIDE "/sys/class/graphics/fb0/stride"
#define FB_BPP "/sys/class/graphics/fb0/bits_per_pixel"
#define ASSET_DIR "/usr/share/xp11h-charger"
#define MAX_FDS 32
#define HOLD_BOOT_MS 800
#define HOLD_PRESS_BOOT_MS 1500
#define UNPLUG_POWEROFF_MS 5000
#define ON_BOOT_SHOW_MS 10000
#define ON_KEY_SHOW_MS 8000
#define SCREEN_BRIGHTNESS "300"
#define LOGICAL_W 1920
#define LOGICAL_H 1200

static void kmsg(const char *msg)
{
	int fd = open("/dev/kmsg", O_WRONLY | O_CLOEXEC);
	if (fd >= 0) {
		dprintf(fd, "xp11h-charger: %s\n", msg);
		close(fd);
	}
}

/* Optional persistent debug ring in the expdb partition (mmcblk0p4, 20 MiB)
 * at offset 4 MiB; enabled only for bring-up builds with
 * -DXP11H_CHARGER_DEBUG, read back with
 * `dd if=/dev/mmcblk0p4 bs=1M skip=4 count=1`. */
#ifndef XP11H_CHARGER_DEBUG
#define XP11H_CHARGER_DEBUG 0
#endif
static char g_dbg[4096];
static size_t g_dbg_len;
static int g_dbg_fd = -1;

static void dbg_log(const char *fmt, ...)
{
#if XP11H_CHARGER_DEBUG
	va_list ap;
	int n;

	if (g_dbg_fd < 0) {
		g_dbg_fd = open("/dev/mmcblk0p4", O_WRONLY | O_CLOEXEC);
		if (g_dbg_fd < 0)
			return;
	}
	va_start(ap, fmt);
	n = vsnprintf(g_dbg + g_dbg_len, sizeof(g_dbg) - g_dbg_len, fmt, ap);
	va_end(ap);
	if (n > 0) {
		g_dbg_len += (size_t)n;
		if (g_dbg_len > sizeof(g_dbg) - 1)
			g_dbg_len = sizeof(g_dbg) - 1;
		(void)!pwrite(g_dbg_fd, g_dbg, sizeof(g_dbg), 4 * 1024 * 1024);
		fsync(g_dbg_fd);
	}
#else
	(void)fmt;
#endif
}

static long now_ms(void)
{
	struct timespec ts;
	clock_gettime(CLOCK_MONOTONIC, &ts);
	return ts.tv_sec * 1000L + ts.tv_nsec / 1000000L;
}

static int write_str(const char *path, const char *val)
{
	int fd = open(path, O_WRONLY | O_CLOEXEC);
	if (fd < 0)
		return -1;
	ssize_t n = write(fd, val, strlen(val));
	close(fd);
	return n == (ssize_t)strlen(val) ? 0 : -1;
}

static int read_int(const char *path)
{
	char buf[32];
	int fd = open(path, O_RDONLY | O_CLOEXEC);
	if (fd < 0)
		return -1;
	ssize_t n = read(fd, buf, sizeof(buf) - 1);
	close(fd);
	if (n <= 0)
		return -1;
	buf[n] = '\0';
	return atoi(buf);
}

static void wait_for_path(const char *path, int timeout_ms)
{
	long start = now_ms();
	while (access(path, F_OK) != 0 && now_ms() - start < timeout_ms)
		usleep(100000);
}

struct fb {
	int fd;
	uint8_t *mem;
	size_t size;
	int w, h, stride, bpp;
};

static struct fb g_fb = { .fd = -1, .mem = NULL };
static uint8_t *g_charge;	/* RGBA 1920x1200 logical canvas */
static int g_assets_ok;

static int fb_init(void)
{
	char buf[64];
	int fd;
	ssize_t n;

	if (g_fb.mem)
		return 0;
	wait_for_path(FB_DEV, 6000);
	wait_for_path(FB_STRIDE, 3000);

	fd = open(FB_VSIZE, O_RDONLY | O_CLOEXEC);
	if (fd < 0)
		return -1;
	n = read(fd, buf, sizeof(buf) - 1);
	close(fd);
	if (n <= 0)
		return -1;
	buf[n] = '\0';
	if (sscanf(buf, "%d,%d", &g_fb.w, &g_fb.h) != 2 || g_fb.w <= 0 || g_fb.h <= 0)
		return -1;
	g_fb.stride = read_int(FB_STRIDE);
	g_fb.bpp = read_int(FB_BPP);
	if (g_fb.stride <= 0 || g_fb.bpp <= 0)
		return -1;
	g_fb.fd = open(FB_DEV, O_RDWR | O_CLOEXEC);
	if (g_fb.fd < 0)
		return -1;
	g_fb.size = (size_t)g_fb.stride * g_fb.h;
	g_fb.mem = mmap(NULL, g_fb.size, PROT_READ | PROT_WRITE, MAP_SHARED,
			g_fb.fd, 0);
	if (g_fb.mem == MAP_FAILED) {
		g_fb.mem = NULL;
		close(g_fb.fd);
		g_fb.fd = -1;
		return -1;
	}
	return 0;
}

static int load_assets(void)
{
	const char *path = ASSET_DIR "/lk_charge.rgba";
	size_t sz = (size_t)LOGICAL_W * LOGICAL_H * 4, got = 0;
	int fd = open(path, O_RDONLY | O_CLOEXEC);

	if (fd < 0) {
		dbg_log("missing %s\n", path);
		return -1;
	}
	g_charge = malloc(sz);
	if (!g_charge) {
		close(fd);
		return -1;
	}
	while (got < sz) {
		ssize_t n = read(fd, g_charge + got, sz - got);
		if (n <= 0)
			break;
		got += (size_t)n;
	}
	close(fd);
	if (got != sz) {
		free(g_charge);
		g_charge = NULL;
		return -1;
	}
	g_assets_ok = 1;
	dbg_log("assets ok\n");
	return 0;
}

/* Write the logical 1920x1200 RGBA image rotated 90 deg clockwise into the
 * raw 1200x1920 panel framebuffer (same mapping Phoc uses for Right Side Up):
 * raw(x_r, y_r) = logical(X = y_r, Y = 1199 - x_r). */
static void render_screen(void)
{
	if (!g_fb.mem || !g_assets_ok || g_fb.bpp != 32)
		return;
	if (g_fb.w == 1200 && g_fb.h == 1920) {
		for (int X = 0; X < LOGICAL_W; X++) {
			uint32_t *dst = (uint32_t *)(g_fb.mem +
						     (size_t)X * g_fb.stride);
			for (int Y = 0; Y < LOGICAL_H; Y++) {
				const uint8_t *p = g_charge +
					((size_t)Y * LOGICAL_W + X) * 4;
				dst[LOGICAL_H - 1 - Y] =
					((uint32_t)p[0] << 16) |
					((uint32_t)p[1] << 8) | p[2];
			}
		}
	} else if (g_fb.w == 1920 && g_fb.h == 1200) {
		for (int Y = 0; Y < LOGICAL_H; Y++) {
			uint32_t *dst = (uint32_t *)(g_fb.mem +
						     (size_t)Y * g_fb.stride);
			for (int X = 0; X < LOGICAL_W; X++) {
				const uint8_t *p = g_charge +
					((size_t)Y * LOGICAL_W + X) * 4;
				dst[X] = ((uint32_t)p[0] << 16) |
					 ((uint32_t)p[1] << 8) | p[2];
			}
		}
	}
}

static void fb_clear(void)
{
	if (g_fb.mem)
		memset(g_fb.mem, 0, g_fb.size);
}

/* ---------- panel power ---------- */
static void screen_on(void)
{
	write_str(DPMS_PATH, "On");
	write_str(BACKLIGHT_POWER, "0");
	write_str(BACKLIGHT_BRIGHTNESS, SCREEN_BRIGHTNESS);
}

static void screen_off(void)
{
	write_str(BACKLIGHT_BRIGHTNESS, "0");
	write_str(BACKLIGHT_POWER, "4");	/* FB_BLANK_POWERDOWN */
	write_str(DPMS_PATH, "Off");
}

static int open_inputs(int *fds)
{
	int n = 0;
	char path[64];
	for (int i = 0; i < MAX_FDS && n < MAX_FDS; i++) {
		snprintf(path, sizeof(path), "/dev/input/event%d", i);
		int fd = open(path, O_RDONLY | O_NONBLOCK | O_CLOEXEC);
		if (fd >= 0)
			fds[n++] = fd;
	}
	return n;
}

/* Hand off to the initramfs normal boot path (RNDIS + mount + switch_root)
 * instead of calling reboot(): the init script checks our exit status. */
static void boot_system(void)
{
	kmsg("power key long press: continuing to boot Ubuntu");
	dbg_log("boot_system: clear fb, exit(0) for switch_root\n");
	fb_clear();
	sync();
	exit(0);
}

int main(void)
{
	int fds[MAX_FDS];
	int nfds = 0;
	long key_down_ms = 0;
	int key_down = 0;
	long unplug_ms = 0;
	int charger_missing = 0;
	long screen_until = 0;
	int screen_is_on = 0;

	kmsg("charger boot mode: entering off-mode charging");
	dbg_log("xp11h-charger start\n");
	wait_for_path(DPMS_PATH, 8000);
	wait_for_path(BACKLIGHT_BRIGHTNESS, 8000);
	if (fb_init() != 0) {
		kmsg("framebuffer init failed");
		dbg_log("fb_init failed\n");
	} else {
		dbg_log("fb %dx%d bpp=%d stride=%d\n", g_fb.w, g_fb.h, g_fb.bpp, g_fb.stride);
	}
	if (load_assets() != 0)
		kmsg("charger sprite missing");

	/* wait a little for the input devices (PMIC keys etc.) to appear */
	for (int i = 0; i < 50; i++) {
		nfds = open_inputs(fds);
		if (nfds > 0)
			break;
		usleep(100000);
	}
	kmsg(nfds > 0 ? "input devices ready" : "no input devices found");
	dbg_log("open_inputs nfds=%d\n", nfds);

	/* show the stock charging screen right away for a few seconds */
	screen_on();
	render_screen();
	screen_is_on = 1;
	screen_until = now_ms() + ON_BOOT_SHOW_MS;

	for (;;) {
		struct pollfd pfd[MAX_FDS];
		for (int i = 0; i < nfds; i++) {
			pfd[i].fd = fds[i];
			pfd[i].events = POLLIN;
			pfd[i].revents = 0;
		}
		int pr = poll(pfd, nfds, 100);
		long now = now_ms();
		if (pr > 0) {
			for (int i = 0; i < nfds; i++) {
				if (!(pfd[i].revents & POLLIN))
					continue;
				struct input_event ev;
				while (read(fds[i], &ev, sizeof(ev)) == sizeof(ev)) {
					if (ev.type == EV_KEY)
						dbg_log("ev fd=%d code=%u val=%d\n", i, ev.code, ev.value);
					if (ev.type == EV_KEY && ev.code == KEY_POWER) {
						if (ev.value == 1 || ev.value == 2) {
							if (!key_down) {
								key_down = 1;
								key_down_ms = now;
								/* wake screen on press */
								screen_on();
								render_screen();
								screen_is_on = 1;
								screen_until = now + ON_KEY_SHOW_MS;
								dbg_log("power press\n");
							}
						} else if (ev.value == 0) {
							long held = key_down ? now - key_down_ms : 0;
							key_down = 0;
							dbg_log("power release held=%ld\n", held);
							if (held >= HOLD_BOOT_MS) {
								kmsg("power key long press released: booting system");
								dbg_log("boot on release\n");
								boot_system();
							} else {
								screen_until = now + ON_KEY_SHOW_MS;
							}
						}
					}
				}
			}
		}
		if (key_down && now - key_down_ms >= HOLD_PRESS_BOOT_MS) {
			kmsg("power key held: booting system");
			dbg_log("boot on hold\n");
			boot_system();
		}
		if (screen_is_on && now >= screen_until) {
			screen_off();
			screen_is_on = 0;
			dbg_log("screen off (timeout)\n");
		}
		int online = read_int(CHARGER_ONLINE);
		if (online == 0) {
			if (!charger_missing) {
				charger_missing = 1;
				unplug_ms = now;
			} else if (now - unplug_ms >= UNPLUG_POWEROFF_MS) {
				kmsg("charger removed: powering off");
				dbg_log("charger removed: poweroff\n");
				screen_off();
				sync();
				reboot(RB_POWER_OFF);
				sleep(1);
			}
		} else {
			charger_missing = 0;
		}
	}
}
