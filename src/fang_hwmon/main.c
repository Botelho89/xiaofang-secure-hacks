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

static int read_proc_hex_int(const char *path, int fallback)
{
	FILE *f = fopen(path, "r");
	if (!f) return fallback;
	int val = fallback;
	if (fscanf(f, "%i", &val) != 1) val = fallback;
	fclose(f);
	return val;
}

static void load_system_tz(char *tz_label, size_t tz_label_sz)
{
	if (tz_label && tz_label_sz > 0) tz_label[0] = '\0';
	FILE *f = fopen("/etc/TZ", "r");
	if (f) {
		char tzbuf[64];
		if (fgets(tzbuf, sizeof(tzbuf), f)) {
			tzbuf[strcspn(tzbuf, "\r\n")] = '\0';
			if (tzbuf[0] != '\0') {
				setenv("TZ", tzbuf, 1);
				if (tz_label && tz_label_sz > 0) {
					/* Extract leading alphabetic TZ abbreviation (e.g. "BRT" from "BRT3") */
					size_t j = 0;
					for (size_t i = 0; tzbuf[i] != '\0' && j < tz_label_sz - 1; i++) {
						char c = tzbuf[i];
						if ((c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z')) {
							tz_label[j++] = c;
						} else if (j > 0) {
							break;
						}
					}
					tz_label[j] = '\0';
				}
			}
		}
		fclose(f);
	}
	tzset();
}

static int find_glyph_index(char c)
{
	const char *p = strchr(OSD_FONT_CHARSET, c);
	if (!p) p = strchr(OSD_FONT_CHARSET, ' ');
	return p ? (int)(p - OSD_FONT_CHARSET) : 0;
}

static int find_font_style(const char *name)
{
	for (int i = 0; i < OSD_FONT_STYLES; i++) {
		if (strcmp(OSD_FONT_NAMES[i], name) == 0) return i;
	}
	return 0; /* default: sans */
}

struct osd_runtime {
	int enabled;
	int show_tz;
	char prefix[40];
	char tz_abbr[16];
	time_t last_sec;
};

static void format_osd_line(const struct osd_runtime *rt, time_t now, char *out, size_t out_sz)
{
	struct tm tm_buf;
	char dt[32] = "1970-01-01 00:00:00";
	if (localtime_r(&now, &tm_buf)) {
		strftime(dt, sizeof(dt), "%Y-%m-%d %H:%M:%S", &tm_buf);
	}
	const char *tz = (rt->show_tz && rt->tz_abbr[0] != '\0') ? rt->tz_abbr : "";
	if (rt->prefix[0] != '\0' && tz[0] != '\0') {
		snprintf(out, out_sz, "%s  %s %s", rt->prefix, dt, tz);
	} else if (rt->prefix[0] != '\0') {
		snprintf(out, out_sz, "%s  %s", rt->prefix, dt);
	} else if (tz[0] != '\0') {
		snprintf(out, out_sz, "%s %s", dt, tz);
	} else {
		snprintf(out, out_sz, "%s", dt);
	}
}

/* Configure Sonix SN98600 ISP OSD channel 0 from /etc/camera.conf (BUG-016). */
static int apply_osd_from_conf(struct osd_runtime *rt_out)
{
	struct osd_runtime local_rt;
	struct osd_runtime *rt = rt_out ? rt_out : &local_rt;
	memset(rt, 0, sizeof(*rt));

	if (access("/proc/isp/osd/0/enable", W_OK) != 0) {
		return 0;
	}

	char osd_en[16] = "0x0";
	char osd_txt[64] = "";
	char osd_font[16] = "sans";
	char osd_pos[24] = "top-left";
	char osd_scale_s[8] = "2";
	char osd_alpha_s[8] = "85";
	char osd_bg[16] = "transparent";
	char osd_tz_s[8] = "1";

	read_conf_value("ISP_OSD", osd_en, sizeof(osd_en));
	read_conf_value("ISP_OSD_TXT", osd_txt, sizeof(osd_txt));
	read_conf_value("ISP_OSD_FONT", osd_font, sizeof(osd_font));
	read_conf_value("ISP_OSD_POS", osd_pos, sizeof(osd_pos));
	read_conf_value("ISP_OSD_SCALE", osd_scale_s, sizeof(osd_scale_s));
	read_conf_value("ISP_OSD_ALPHA", osd_alpha_s, sizeof(osd_alpha_s));
	read_conf_value("ISP_OSD_BG", osd_bg, sizeof(osd_bg));
	read_conf_value("ISP_OSD_TZ", osd_tz_s, sizeof(osd_tz_s));

	if (strcmp(osd_en, "0x1") != 0 && strcmp(osd_en, "1") != 0) {
		write_sysfs("/proc/isp/osd/0/enable", "0x0\n");
		rt->enabled = 0;
		return 0;
	}

	load_system_tz(rt->tz_abbr, sizeof(rt->tz_abbr));
	rt->show_tz = (strcmp(osd_tz_s, "0") != 0) ? 1 : 0;

	/* Filter custom text to supported mixed-case charset */
	size_t plen = 0;
	for (size_t i = 0; osd_txt[i] != '\0' && plen < sizeof(rt->prefix) - 1; i++) {
		if (strchr(OSD_FONT_CHARSET, osd_txt[i]) != NULL) {
			rt->prefix[plen++] = osd_txt[i];
		}
	}
	while (plen > 0 && rt->prefix[plen - 1] == ' ') plen--;
	rt->prefix[plen] = '\0';

	int style = find_font_style(osd_font);
	int scale = atoi(osd_scale_s);
	if (scale < 1) scale = 1;
	if (scale > 3) scale = 3;

	int alpha_pct = atoi(osd_alpha_s);
	if (alpha_pct < 20) alpha_pct = 20;
	if (alpha_pct > 100) alpha_pct = 100;
	unsigned int txt_alpha = (unsigned int)((alpha_pct * 255 + 50) / 100);
	unsigned int bg_alpha = (strcmp(osd_bg, "box") == 0) ? 0x55 : 0x00;

	/* Format initial line and build dynamic 32-char template (hardware requires 2048B = 32 x 64B) */
	time_t now = time(NULL);
	char line[96];
	format_osd_line(rt, now, line, sizeof(line));

	char tpl[33];
	const char *base = "0123456789:- ";
	size_t tlen = strlen(base);
	memcpy(tpl, base, tlen);
	tpl[tlen] = '\0';

	for (size_t i = 0; line[i] != '\0' && tlen < 32; i++) {
		if (strchr(tpl, line[i]) == NULL) {
			tpl[tlen++] = line[i];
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
		memcpy(font_buf + (size_t)i * OSD_GLYPH_BYTES, OSD_FONT_GLYPHS[style][idx], OSD_GLYPH_BYTES);
	}

	/* Compute pixel coordinates for selected corner */
	int frame_w = read_proc_hex_int("/proc/isp/osd/0/width", 1920);
	int frame_h = read_proc_hex_int("/proc/isp/osd/0/height", 1080);
	if (frame_w < 320) frame_w = 1920;
	if (frame_h < 240) frame_h = 1080;

	int char_w = 16 * scale;
	int char_h = 16 * scale;
	int text_w = (int)strlen(line) * char_w;
	int margin = 24;
	int pos_x = margin;
	int pos_y = margin;

	if (strcmp(osd_pos, "top-right") == 0) {
		pos_x = frame_w - text_w - margin;
		pos_y = margin;
	} else if (strcmp(osd_pos, "bottom-left") == 0) {
		pos_x = margin;
		pos_y = frame_h - char_h - margin;
	} else if (strcmp(osd_pos, "bottom-right") == 0) {
		pos_x = frame_w - text_w - margin;
		pos_y = frame_h - char_h - margin;
	}
	if (pos_x < 0) pos_x = 0;
	if (pos_y < 0) pos_y = 0;

	char gain_s[16], pos_s[32], ta_s[16], ba_s[16];
	snprintf(gain_s, sizeof(gain_s), "0x%x\n", scale);
	snprintf(pos_s, sizeof(pos_s), "0x%x 0x%x\n", pos_x, pos_y);
	snprintf(ta_s, sizeof(ta_s), "0x%08x\n", txt_alpha);
	snprintf(ba_s, sizeof(ba_s), "0x%08x\n", bg_alpha);

	write_sysfs("/proc/isp/osd/0/enable", "0x0\n");
	write_proc_bytes("/proc/isp/osd/0/template", tpl, 32);
	write_proc_bytes("/proc/isp/osd/0/font", font_buf, sizeof(font_buf));
	write_sysfs("/proc/isp/osd/0/size", "0x2\n");
	write_sysfs("/proc/isp/osd/0/gain", gain_s);
	write_sysfs("/proc/isp/osd/0/position", pos_s);
	write_sysfs("/proc/isp/osd/0/txt-color", "0x00ffffff\n");
	write_sysfs("/proc/isp/osd/0/edg-color", "0x00000000\n");
	write_sysfs("/proc/isp/osd/0/bgd-color", "0x00000000\n");
	write_sysfs("/proc/isp/osd/0/txt-transparent", ta_s);
	write_sysfs("/proc/isp/osd/0/edg-transparent", "0x00000000\n");
	write_sysfs("/proc/isp/osd/0/bgd-transparent", ba_s);
	write_sysfs("/proc/isp/osd/0/timestamp", "0x0\n");
	write_proc_bytes("/proc/isp/osd/0/txt", line, strlen(line));
	write_sysfs("/proc/isp/osd/0/enable", "0x1\n");

	rt->enabled = 1;
	rt->last_sec = now;
	return 0;
}

static void update_osd_clock(struct osd_runtime *rt)
{
	if (!rt->enabled) return;
	time_t now = time(NULL);
	if (now == rt->last_sec) return;
	rt->last_sec = now;

	char line[96];
	format_osd_line(rt, now, line, sizeof(line));
	write_proc_bytes("/proc/isp/osd/0/txt", line, strlen(line));
}

int main(int argc, char **argv)
{
	int enable_ir = 1;
	for (int i = 1; i < argc; i++) {
		if (strcmp(argv[i], "--no-ir") == 0) {
			enable_ir = 0;
		} else if (strcmp(argv[i], "--apply-osd") == 0) {
			return apply_osd_from_conf(NULL);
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
	struct osd_runtime osd_rt;
	apply_osd_from_conf(&osd_rt);

	/* Run initial IR check on tick 2 (1s after startup, matching legacy sleep 1) */
	while (g_running) {
		int do_reload = 0;
		if (g_reload) {
			g_reload = 0;
			do_reload = 1;
			apply_osd_from_conf(&osd_rt);
		}

		/* 0. Local-time OSD clock update (1x/sec, zero fork/exec) */
		update_osd_clock(&osd_rt);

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
		if (enable_ir && (do_reload || (tick >= 2 && (tick % IR_POLL_TICKS) == 2))) {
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
