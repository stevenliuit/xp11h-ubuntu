// SPDX-License-Identifier: GPL-2.0-only
/*
 * Minimal "off-mode charging" helper for the Seewo XP11H initramfs.
 *
 * When the tablet is powered off with a charger / USB-C cable attached, the
 * MT6771 boot chain boots the kernel in charger boot mode (boot_reason=1).
 * Stock Android's ramdisk looks at that boot reason and stays in its charging
 * UI; our mainline initramfs used to ignore it and switch_root() into Ubuntu,
 * which looked like "the tablet turned itself back on after shutdown".
 *
 * The initramfs runs this helper instead when boot_reason=1 and a valid
 * Ubuntu rootfs is present:
 *   - blank the display (DPMS Off, backlight 0) so it behaves as off;
 *   - no RNDIS / network / rootfs is brought up; charging continues in the
 *     kernel (mt6370-charger);
 *   - hold KEY_POWER for 3 s to reboot into the normal system;
 *   - if the charger is unplugged for >5 s, power the board off.
 *
 * Build: aarch64-linux-gnu-gcc -O2 -static -o xp11h-charger xp11h-charger.c
 */
#define _GNU_SOURCE
#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <linux/input.h>
#include <poll.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/reboot.h>
#include <sys/stat.h>
#include <sys/types.h>
#include <time.h>
#include <unistd.h>

#define CHARGER_ONLINE "/sys/class/power_supply/mt6370-charger/online"
#define BACKLIGHT_BRIGHTNESS "/sys/class/backlight/backlight/brightness"
#define BACKLIGHT_POWER "/sys/class/backlight/backlight/bl_power"
#define DPMS_PATH "/sys/class/drm/card0-DSI-1/dpms"
#define MAX_FDS 32
#define HOLD_BOOT_MS 3000
#define UNPLUG_POWEROFF_MS 5000

static void kmsg(const char *msg)
{
	int fd = open("/dev/kmsg", O_WRONLY | O_CLOEXEC);
	if (fd >= 0) {
		dprintf(fd, "xp11h-charger: %s\n", msg);
		close(fd);
	}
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

static void screen_off(void)
{
	write_str(BACKLIGHT_BRIGHTNESS, "0");
	write_str(BACKLIGHT_POWER, "4");	/* FB_BLANK_POWERDOWN */
	write_str(DPMS_PATH, "Off");
}

static void wait_for_path(const char *path, int timeout_ms)
{
	long start = now_ms();
	while (access(path, F_OK) != 0 && now_ms() - start < timeout_ms)
		usleep(100000);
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

int main(void)
{
	int fds[MAX_FDS];
	int nfds;
	long key_down_ms = 0;
	int key_down = 0;
	long unplug_ms = 0;
	int charger_missing = 0;
	long last_screen_check = 0;

	kmsg("charger boot mode: entering off-mode charging");
	wait_for_path(DPMS_PATH, 8000);
	wait_for_path(BACKLIGHT_BRIGHTNESS, 8000);
	screen_off();
	last_screen_check = now_ms();

	/* wait a little for the input devices (PMIC keys etc.) to appear */
	for (int i = 0; i < 50; i++) {
		nfds = open_inputs(fds);
		if (nfds > 0)
			break;
		usleep(100000);
	}
	kmsg(nfds > 0 ? "input devices ready" : "no input devices found");

	for (;;) {
		struct pollfd pfd[MAX_FDS];
		for (int i = 0; i < nfds; i++) {
			pfd[i].fd = fds[i];
			pfd[i].events = POLLIN;
			pfd[i].revents = 0;
		}
		int pr = poll(pfd, nfds, 200);
		long now = now_ms();
		if (pr > 0) {
			for (int i = 0; i < nfds; i++) {
				if (!(pfd[i].revents & POLLIN))
					continue;
				struct input_event ev;
				while (read(fds[i], &ev, sizeof(ev)) == sizeof(ev)) {
					if (ev.type == EV_KEY && ev.code == KEY_POWER) {
						if (ev.value == 1 || ev.value == 2) {
							if (!key_down) {
								key_down = 1;
								key_down_ms = now;
							}
						} else if (ev.value == 0) {
							key_down = 0;
						}
					}
				}
			}
		}
		if (key_down && now - key_down_ms >= HOLD_BOOT_MS) {
			kmsg("power key held 3s: rebooting into system");
			sync();
			reboot(RB_AUTOBOOT);
			sleep(1);
			key_down = 0;
		}
		if (now - last_screen_check >= 2000) {
			screen_off();
			last_screen_check = now;
		}
		int online = read_int(CHARGER_ONLINE);
		if (online == 0) {
			if (!charger_missing) {
				charger_missing = 1;
				unplug_ms = now;
			} else if (now - unplug_ms >= UNPLUG_POWEROFF_MS) {
				kmsg("charger removed: powering off");
				sync();
				reboot(RB_POWER_OFF);
				sleep(1);
			}
		} else {
			charger_missing = 0;
		}
	}
}
