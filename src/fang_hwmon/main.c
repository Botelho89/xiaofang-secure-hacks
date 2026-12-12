/* ============================================================================
 * fang-hwmon - Unified Hardware Supervisor Daemon (XiaoFang 1S / SN98600)
 * ============================================================================
 * Replaces the shell polling loops in 03-button-daemon (500ms) and
 * fang-ir-control (2s), eliminating ~216,000 fork/exec calls per day.
 *
 * Responsibilities:
 *   1. SETUP button monitor (GPIO 2, 500ms tick, 3.0s hold -> AP/Client toggle)
 *   2. LDR / IR-Cut & Day/Night ISP profile controller (2.0s tick, 4s debounce)
 *
 * Signals:
 *   SIGHUP  - Re-read /etc/camera.conf immediately (e.g. IR_MODE change)
 *   SIGTERM / SIGINT - Clean exit
 * ========================================================================== */

#define _GNU_SOURCE
#include <errno.h>
#include <fcntl.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <syslog.h>
#include <sys/stat.h>
#include <sys/time.h>
#include <sys/types.h>
#include <sys/wait.h>
#include <time.h>
#include <unistd.h>

#include "osd_font.h"

#define CONF_FILE       "/etc/camera.conf"
#define MODE_FILE       "/var/run/wifi_mode"
#define WIFI_LOG_FILE   "/tmp/wifi_switch.log"
#define PID_FILE        "/var/run/fang-hwmon.pid"

#define TICK_US         500000  /* 500 ms */
#define BTN_HOLD_TICKS  6       /* 6 x 500ms = 3.0 s */
#define IR_POLL_TICKS   4       /* 4 x 500ms = 2.0 s */
#define IR_DEBOUNCE     2       /* 2 x 2.0s  = 4.0 s */

enum ir_state {
	IR_STATE_UNKNOWN = 0,
	IR_STATE_DAY,
	IR_STATE_NIGHT,
	IR_STATE_FORCE_DAY,
	IR_STATE_FORCE_NIGHT
};

static volatile sig_atomic_t g_running = 1;
static volatile sig_atomic_t g_reload  = 0;

static void handle_signal(int sig)
{
	if (sig == SIGHUP) {
		g_reload = 1;
	} else {
		g_running = 0;
	}
}

static int write_sysfs(const char *path, const char *val)
{
	int fd = open(path, O_WRONLY);
	if (fd < 0) return -1;
	ssize_t n = write(fd, val, strlen(val));
	close(fd);
	return (n >= 0) ? 0 : -1;
}

static void log_wifi_event(const char *msg)
{
	syslog(LOG_NOTICE, "%s", msg);

	FILE *f = fopen(WIFI_LOG_FILE, "a");
	if (f) {
		time_t now = time(NULL);
		struct tm tm_buf;
		char ts[32] = "1970-01-01 00:00:00";
		if (localtime_r(&now, &tm_buf)) {
			strftime(ts, sizeof(ts), "%Y-%m-%d %H:%M:%S", &tm_buf);
		}
		fprintf(f, "%s [BUTTON-SETUP] %s\n", ts, msg);
		fclose(f);
	}
}

/* Fork + exec a helper binary without invoking /bin/sh.
 * When wait_child == 0, double-fork so PID 1 reaps the background process. */
static int run_cmd(char *const argv[], int wait_child)
{
	pid_t pid = fork();
	if (pid < 0) return -1;
	if (pid == 0) {
		if (!wait_child) {
			pid_t pid2 = fork();
			if (pid2 < 0) _exit(127);
			if (pid2 > 0) _exit(0);
		}
		int devnull = open("/dev/null", O_RDWR);
		if (devnull >= 0) {
			dup2(devnull, STDIN_FILENO);
			dup2(devnull, STDOUT_FILENO);
			dup2(devnull, STDERR_FILENO);
			if (devnull > 2) close(devnull);
		}
		execv(argv[0], argv);
		_exit(127);
	}

	int status = 0;
	while (waitpid(pid, &status, 0) < 0) {
		if (errno != EINTR) return -1;
	}
	if (!wait_child) return 0;
	return WIFEXITED(status) ? WEXITSTATUS(status) : -1;
}

/* Read first character ('0' or '1') from gpio_aud read 2 without /bin/sh. */
static int read_ldr_value(void)
{
	int pfd[2];
	if (pipe(pfd) < 0) return -1;

	pid_t pid = fork();
	if (pid < 0) {
		close(pfd[0]);
		close(pfd[1]);
		return -1;
	}
	if (pid == 0) {
		close(pfd[0]);
		dup2(pfd[1], STDOUT_FILENO);
		close(pfd[1]);
		int devnull = open("/dev/null", O_RDWR);
		if (devnull >= 0) {
			dup2(devnull, STDIN_FILENO);
			dup2(devnull, STDERR_FILENO);
			if (devnull > 2) close(devnull);
		}
		char *argv[] = { "/usr/bin/gpio_aud", "read", "2", NULL };
		execv(argv[0], argv);
		_exit(127);
	}

	close(pfd[1]);
	char buf[16];
	ssize_t n = read(pfd[0], buf, sizeof(buf) - 1);
	close(pfd[0]);

	int status = 0;
	while (waitpid(pid, &status, 0) < 0) {
		if (errno != EINTR) break;
	}

	if (n <= 0) return -1;
	buf[n] = '\0';
	for (ssize_t i = 0; i < n; i++) {
		if (buf[i] == '0') return 0;
		if (buf[i] == '1') return 1;
	}
	return -1;
}

/* Setup button on GPIO 2: returns 1 if pressed (active LOW), 0 otherwise. */
static int is_button_pressed(void)
{
	int fd = open("/sys/class/gpio/gpio2/value", O_RDONLY);
	if (fd >= 0) {
		char c = '1';
		ssize_t n = read(fd, &c, 1);
		close(fd);
		return (n == 1 && c == '0') ? 1 : 0;
	}

	/* Fallback to vendor register utility if sysfs GPIO is unavailable */
	if (access("/usr/bin/gpio_led", X_OK) == 0) {
		char *argv[] = { "/usr/bin/gpio_led", "-n", "2", "-m", "0", NULL };
		return (run_cmd(argv, 1) == 0) ? 1 : 0;
	}
	return 0;
}

static void init_button_gpios(void)
{
	struct stat st;
	if (stat("/sys/class/gpio", &st) != 0) return;

	if (stat("/sys/class/gpio/gpio2", &st) != 0) {
		write_sysfs("/sys/class/gpio/export", "2");
	}
	write_sysfs("/sys/class/gpio/gpio2/direction", "in");

	if (stat("/sys/class/gpio/gpio3", &st) != 0) {
		write_sysfs("/sys/class/gpio/export", "3");
	}
	write_sysfs("/sys/class/gpio/gpio3/direction", "out");
}

static void trigger_network_toggle(void)
{
	log_wifi_event("[!] SETUP button held for 3 seconds! Triggering network toggle...");

	char mode[32] = "unknown";
	FILE *f = fopen(MODE_FILE, "r");
	if (f) {
		if (fgets(mode, sizeof(mode), f)) {
			mode[strcspn(mode, "\r\n")] = '\0';
		}
		fclose(f);
	}

	if (strcmp(mode, "ap") == 0) {
		log_wifi_event("[+] Exiting AP Hotspot -> Requesting connection as Wi-Fi Client...");
		char *argv[] = { "/etc/scripts/01-network", "client", NULL };
		run_cmd(argv, 0);
	} else {
		log_wifi_event("[!] Switching to Access Point Mode (Recovery Hotspot)...");
		if (access("/usr/bin/fang-led", X_OK) == 0) {
			char *blink_argv[] = { "/usr/bin/fang-led", "blink", "blue", "6", "150", NULL };
			run_cmd(blink_argv, 1);
		}
		char *argv[] = { "/etc/scripts/01-network", "ap", NULL };
		run_cmd(argv, 0);
	}
}

static void init_ir_gpios(void)
{
	char *c1[] = { "/usr/bin/gpio_ms1", "-n", "2", "-m", "1", "-v", "1", NULL };
	char *c2[] = { "/usr/bin/gpio_aud", "write", "1", "1", "0", NULL };
	char *c3[] = { "/usr/bin/gpio_aud", "write", "0", "2", "1", NULL };
	char *c4[] = { "/usr/bin/gpio_aud", "write", "1", "0", "0", NULL };
	run_cmd(c1, 1);
	run_cmd(c2, 1);
	run_cmd(c3, 1);
	run_cmd(c4, 1);
}

static void apply_day_profile(void)
{
	syslog(LOG_INFO, "IR-Control: applying day profile");
	char *c1[] = { "/usr/bin/gpio_ms1", "-n", "2", "-m", "1", "-v", "1", NULL };
	char *c2[] = { "/usr/bin/gpio_aud", "write", "1", "0", "0", NULL };
	char *c3[] = { "/usr/bin/fang-isp-apply", "day", NULL };
	run_cmd(c1, 1);
	run_cmd(c2, 1);
	run_cmd(c3, 1);
}

static void apply_night_profile(void)
{
	syslog(LOG_INFO, "IR-Control: applying night profile");
	/* Zero saturation before retracting IR-cut to avoid a brief pink flash */
	write_sysfs("/proc/isp/filter/saturation", "0x0\n");
	char *c1[] = { "/usr/bin/gpio_aud", "write", "1", "0", "1", NULL };
	char *c2[] = { "/usr/bin/gpio_ms1", "-n", "2", "-m", "1", "-v", "0", NULL };
	char *c3[] = { "/usr/bin/fang-isp-apply", "night", NULL };
	run_cmd(c1, 1);
	run_cmd(c2, 1);
	run_cmd(c3, 1);
}

/* Read IR_MODE from /etc/camera.conf (auto | day | night). */
static void read_ir_mode(char *out, size_t out_sz)
{
	snprintf(out, out_sz, "auto");
	FILE *f = fopen(CONF_FILE, "r");
	if (!f) return;

	char line[256];
	while (fgets(line, sizeof(line), f)) {
		if (strncmp(line, "IR_MODE=", 8) == 0) {
			char *val = line + 8;
			val[strcspn(val, "\r\n")] = '\0';
			/* Strip optional surrounding quotes */
			size_t len = strlen(val);
			if (len >= 2 && ((val[0] == '"' && val[len - 1] == '"') ||
			                 (val[0] == '\'' && val[len - 1] == '\''))) {
				val[len - 1] = '\0';
				val++;
			}
			if (val[0] != '\0') {
				snprintf(out, out_sz, "%.*s", (int)(out_sz - 1), val);
			}
		}
	}
	fclose(f);
}

static void write_pidfile(const char *path)
{
	FILE *f = fopen(path, "w");
	if (f) {
		fprintf(f, "%d\n", (int)getpid());
		fclose(f);
	}
}

/* Read a KEY=value entry from /etc/camera.conf (strips optional quotes). */
static int read_conf_value(const char *key, char *out, size_t out_sz)
{
	FILE *f = fopen(CONF_FILE, "r");
	if (!f) return -1;

	size_t klen = strlen(key);
	char line[256];
	int found = -1;
	while (fgets(line, sizeof(line), f)) {
		if (strncmp(line, key, klen) == 0 && line[klen] == '=') {
			char *val = line + klen + 1;
			val[strcspn(val, "\r\n")] = '\0';
			size_t len = strlen(val);
			if (len >= 2 && ((val[0] == '"' && val[len - 1] == '"') ||
			                 (val[0] == '\'' && val[len - 1] == '\''))) {
				val[len - 1] = '\0';
				val++;
			}
			snprintf(out, out_sz, "%.*s", (int)(out_sz - 1), val);
			found = 0;
		}
	}
	fclose(f);
	return found;
}

static int write_proc_bytes(const char *path, const void *buf, size_t len)
{
	int fd = open(path, O_WRONLY);
	if (fd < 0) return -1;
	ssize_t n = write(fd, buf, len);
	close(fd);
	return (n == (ssize_t)len) ? 0 : -1;
}

/* Propagate /etc/TZ offset into Linux kernel sys_tz so snx_isp OSD timestamp
 * reflects local time instead of UTC. */
static void sync_kernel_timezone(void)
{
	FILE *f = fopen("/etc/TZ", "r");
	if (f) {
		char tzbuf[64];
		if (fgets(tzbuf, sizeof(tzbuf), f)) {
			tzbuf[strcspn(tzbuf, "\r\n")] = '\0';
			if (tzbuf[0] != '\0') {
				setenv("TZ", tzbuf, 1);
			}
		}
		fclose(f);
	}
	tzset();
	struct timezone tz;
	tz.tz_minuteswest = (int)(timezone / 60);
	tz.tz_dsttime = 0;
	settimeofday(NULL, &tz);
}

static int find_glyph_index(char c)
{
	const char *p = strchr(OSD_FONT_CHARSET, c);
	if (!p) p = strchr(OSD_FONT_CHARSET, ' ');
	return p ? (int)(p - OSD_FONT_CHARSET) : 0;
}

/* Configure Sonix SN98600 ISP OSD channel 0 from /etc/camera.conf (BUG-016). */
static int apply_osd_from_conf(void)
{
	if (access("/proc/isp/osd/0/enable", W_OK) != 0) {
		return 0;
	}

	char osd_en[16] = "0x0";
	char osd_txt[64] = "";
	read_conf_value("ISP_OSD", osd_en, sizeof(osd_en));
	read_conf_value("ISP_OSD_TXT", osd_txt, sizeof(osd_txt));

	if (strcmp(osd_en, "0x1") != 0 && strcmp(osd_en, "1") != 0) {
		write_sysfs("/proc/isp/osd/0/enable", "0x0\n");
		return 0;
	}

	sync_kernel_timezone();

	/* Uppercase custom text and filter to supported font charset */
	char upper_txt[48];
	size_t ulen = 0;
	for (size_t i = 0; osd_txt[i] != '\0' && ulen < sizeof(upper_txt) - 2; i++) {
		char c = osd_txt[i];
		if (c >= 'a' && c <= 'z') c = (char)(c - ('a' - 'A'));
		if (strchr(OSD_FONT_CHARSET, c) != NULL) {
			upper_txt[ulen++] = c;
		}
	}
	/* Trim trailing spaces and append single separator space before timestamp */
	while (ulen > 0 && upper_txt[ulen - 1] == ' ') ulen--;
	if (ulen > 0) upper_txt[ulen++] = ' ';
	upper_txt[ulen] = '\0';

	/* Build dynamic 32-char template (hardware requires exact 2048B = 32 x 64B font):
	 * first 14 chars cover the kernel timestamp; remaining 18 slots hold unique custom chars. */
	char tpl[33];
	const char *base = "0123456789/: -";
	size_t tlen = strlen(base);
	memcpy(tpl, base, tlen);
	tpl[tlen] = '\0';

	for (size_t i = 0; i < ulen && tlen < 32; i++) {
		if (strchr(tpl, upper_txt[i]) == NULL) {
			tpl[tlen++] = upper_txt[i];
			tpl[tlen] = '\0';
		}
	}
	while (tlen < 32) {
		tpl[tlen++] = ' ';
	}
	tpl[32] = '\0';

	uint8_t font_buf[32 * OSD_GLYPH_BYTES];
	for (int i = 0; i < 32; i++) {
		int idx = find_glyph_index(tpl[i]);
		memcpy(font_buf + (size_t)i * OSD_GLYPH_BYTES, OSD_FONT_GLYPHS[idx], OSD_GLYPH_BYTES);
	}

	write_sysfs("/proc/isp/osd/0/enable", "0x0\n");
	write_proc_bytes("/proc/isp/osd/0/template", tpl, 32);
	write_proc_bytes("/proc/isp/osd/0/font", font_buf, sizeof(font_buf));
	write_sysfs("/proc/isp/osd/0/size", "0x2\n");
	write_sysfs("/proc/isp/osd/0/gain", "0x2\n");
	write_sysfs("/proc/isp/osd/0/position", "0x20 0x20\n");
	write_sysfs("/proc/isp/osd/0/txt-color", "0x00ffffff\n");
	write_sysfs("/proc/isp/osd/0/edg-color", "0x00000000\n");
	write_sysfs("/proc/isp/osd/0/bgd-color", "0x00000000\n");
	write_sysfs("/proc/isp/osd/0/txt-transparent", "0x000000ff\n");
	write_sysfs("/proc/isp/osd/0/edg-transparent", "0x000000ff\n");
	write_sysfs("/proc/isp/osd/0/bgd-transparent", "0x00000060\n");
	write_proc_bytes("/proc/isp/osd/0/txt", upper_txt, strlen(upper_txt));
	write_sysfs("/proc/isp/osd/0/timestamp", "0x1\n");
	write_sysfs("/proc/isp/osd/0/enable", "0x1\n");
	return 0;
}

int main(int argc, char **argv)
{
	int enable_ir = 1;
	for (int i = 1; i < argc; i++) {
		if (strcmp(argv[i], "--no-ir") == 0) {
			enable_ir = 0;
		} else if (strcmp(argv[i], "--apply-osd") == 0) {
			return apply_osd_from_conf();
		} else if (strcmp(argv[i], "-h") == 0 || strcmp(argv[i], "--help") == 0) {
			printf("Usage: fang-hwmon [--no-ir | --apply-osd]\n");
			return 0;
		}
	}

	openlog("fang-hwmon", LOG_PID, LOG_DAEMON);

	struct sigaction sa;
	memset(&sa, 0, sizeof(sa));
	sa.sa_handler = handle_signal;
	sigaction(SIGTERM, &sa, NULL);
	sigaction(SIGINT, &sa, NULL);
	sigaction(SIGHUP, &sa, NULL);

	write_pidfile(PID_FILE);
	init_button_gpios();
	if (enable_ir) {
		init_ir_gpios();
	}

	syslog(LOG_INFO, "Started unified hardware monitor (GPIO 2 button%s)",
	       enable_ir ? " + LDR/IR-Cut" : "");

	int btn_hold = 0;
	int tick = 0;
	enum ir_state ir_cur = IR_STATE_UNKNOWN;
	int ir_target_ldr = -1;
	int ir_debounce = 0;

	/* Run initial IR check on tick 2 (1s after startup, matching legacy sleep 1) */
	while (g_running) {
		/* 1. SETUP button check (every 500ms) */
		if (is_button_pressed()) {
			btn_hold++;
			if (btn_hold >= BTN_HOLD_TICKS) {
				trigger_network_toggle();
				/* Debounce: wait until button is released */
				while (g_running && is_button_pressed()) {
					usleep(TICK_US);
				}
				btn_hold = 0;
			}
		} else {
			btn_hold = 0;
		}

		/* 2. IR-Cut / LDR check (every 2.0s or immediately on SIGHUP) */
		if (enable_ir && (g_reload || (tick >= 2 && (tick % IR_POLL_TICKS) == 2))) {
			g_reload = 0;
			char ir_mode[32];
			read_ir_mode(ir_mode, sizeof(ir_mode));

			if (strcmp(ir_mode, "day") == 0) {
				if (ir_cur != IR_STATE_FORCE_DAY) {
					apply_day_profile();
					ir_cur = IR_STATE_FORCE_DAY;
				}
				ir_debounce = 0;
			} else if (strcmp(ir_mode, "night") == 0) {
				if (ir_cur != IR_STATE_FORCE_NIGHT) {
					apply_night_profile();
					ir_cur = IR_STATE_FORCE_NIGHT;
				}
				ir_debounce = 0;
			} else {
				/* Automatic mode (IR_MODE=auto) */
				int ldr = read_ldr_value();
				if (ldr == 0 || ldr == 1) {
					enum ir_state ldr_state = (ldr == 1) ? IR_STATE_DAY : IR_STATE_NIGHT;
					if (ir_cur == IR_STATE_UNKNOWN ||
					    ir_cur == IR_STATE_FORCE_DAY ||
					    ir_cur == IR_STATE_FORCE_NIGHT) {
						ir_cur = ldr_state;
						ir_debounce = 0;
						if (ir_cur == IR_STATE_DAY) apply_day_profile();
						else apply_night_profile();
					} else if (ldr_state != ir_cur) {
						if (ldr == ir_target_ldr) {
							ir_debounce++;
							if (ir_debounce >= IR_DEBOUNCE) {
								ir_cur = ldr_state;
								ir_debounce = 0;
								if (ir_cur == IR_STATE_DAY) apply_day_profile();
								else apply_night_profile();
							}
						} else {
							ir_target_ldr = ldr;
							ir_debounce = 1;
						}
					} else {
						ir_debounce = 0;
					}
				}
			}
		}

		tick++;
		if (g_running) {
			usleep(TICK_US);
		}
	}

	unlink(PID_FILE);
	syslog(LOG_INFO, "Stopped cleanly");
	closelog();
	return 0;
}
