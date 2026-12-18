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
#include <arpa/inet.h>
#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <linux/if_ether.h>
#include <linux/if_packet.h>
#include <net/if.h>
#include <netdb.h>
#include <netinet/in.h>
#include <signal.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <syslog.h>
#include <sys/ioctl.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <sys/time.h>
#include <sys/types.h>
#include <sys/wait.h>
#include <time.h>
#include <unistd.h>

#include "motion_math.h"
#include "osd_font.h"

#define CONF_FILE       "/etc/camera.conf"
#define MD_CONF_FILE    "/etc/motion.conf"
#define MD_STATE_FILE   "/tmp/motion_state"
#define MD_STATE_TMP    "/tmp/motion_state.tmp"
#define MD_EVENTS_LOG   "/tmp/motion_events.log"
#define MD_SNAP_DIR     "/media/motion"
#define MD_SNAP_IDX     "/media/motion/events.idx"
#define MD_SNAP_IDX_TMP "/media/motion/events.idx.tmp"
#define RTSP_PID_FILE   "/var/run/rtsp-server.pid"
#define SNAP_PREVIEW    "/tmp/preview.jpg"
#define SNAP_REQ_FILE   "/tmp/snapshot_req"
#define SNAP_LOCK_DIR   "/tmp/snapshot.lock"
#define MODE_FILE       "/var/run/wifi_mode"
#define WIFI_LOG_FILE   "/tmp/wifi_switch.log"
#define PID_FILE        "/var/run/fang-hwmon.pid"

#define TICK_US            500000  /* 500 ms */
#define BTN_HOLD_TICKS     6       /* 6 x 500ms = 3.0 s */
#define IR_POLL_TICKS      4       /* 4 x 500ms = 2.0 s */
#define IR_DEBOUNCE        2       /* 2 x 2.0s  = 4.0 s */
#define MD_IR_SUPPRESS_SEC 6       /* ignore IR-cut flash for 6s */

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

/* ============================================================================
 * Hardware Motion Detection Engine (/proc/isp/md/2, 16x12 grid, 0% CPU)
 * ========================================================================== */

struct md_runtime {
	int      enabled;
	int      sensitivity;
	int      threshold;
	int      min_blocks;
	int      min_ticks;
	int      cluster_only;
	int      max_flash_pct;
	int      cooldown;
	int      save_snapshot;
	int      max_snapshots;
	uint32_t mask[MD_WORDS];
	uint32_t last_reports[MD_WORDS];
	int      last_active_blocks;
	int      last_largest_cluster;
	int      streak_ticks;
	int      last_flash_rejected;
	time_t   suppress_until;
	time_t   last_trigger;
	time_t   last_state_write;
	unsigned int event_count;
	char     last_event_file[40];
	/* Non-blocking snapshot capture state machine */
	int      snap_pending;
	int      snap_own_lock;
	time_t   snap_deadline;
	time_t   snap_ts;
	int      snap_blocks;
	uint32_t snap_reports[MD_WORDS];
	uint32_t snap_mask[MD_WORDS];
	char     webhook_url[256];
};

/* ============================================================================
 * Auto-Presence Engine (Home / Away by Phone MAC via raw ARP + mDNS wake)
 * ========================================================================== */

#define PRES_IFACE          "wlan0"
#define PRES_PROBE_INTERVAL 30  /* seconds between direct ARP+mDNS probes */
#define PRES_SWEEP_BATCH    32  /* IPs per 500ms tick during /24 discovery */

enum pres_state {
	PRES_UNKNOWN = 0,
	PRES_HOME,
	PRES_AWAY
};

struct presence_dev {
	uint8_t  mac[6];
	char     label[PRESENCE_LABEL_LEN];
	uint32_t last_ip;    /* network byte order */
	time_t   last_seen;
};

struct presence_runtime {
	int                  enable;
	int                  timeout_min;
	int                  privacy_mode;
	int                  num_devs;
	struct presence_dev  devs[PRESENCE_MAX_DEVS];
	enum pres_state      state;
	int                  rtsp_stopped_by_privacy;
	int                  arp_fd;
	int                  udp_fd;
	int                  ifindex;
	uint8_t              local_mac[6];
	uint32_t             local_ip;
	uint32_t             local_mask;
	time_t               start_time;
	time_t               last_probe;
	int                  sweep_host; /* 0 = idle, 1..254 = active sweep */
};

struct __attribute__((packed)) arp_eth_pkt {
	uint8_t  eth_dst[6];
	uint8_t  eth_src[6];
	uint16_t eth_type;
	uint16_t htype;
	uint16_t ptype;
	uint8_t  hlen;
	uint8_t  plen;
	uint16_t oper;
	uint8_t  sha[6];
	uint32_t spa;
	uint8_t  tha[6];
	uint32_t tpa;
};

static int get_iface_info(const char *ifname, int *ifindex,
                          uint8_t mac[6], uint32_t *ip, uint32_t *mask)
{
	int fd = socket(AF_INET, SOCK_DGRAM, 0);
	if (fd < 0) return -1;

	struct ifreq ifr;
	memset(&ifr, 0, sizeof(ifr));
	snprintf(ifr.ifr_name, sizeof(ifr.ifr_name), "%s", ifname);

	if (ioctl(fd, SIOCGIFINDEX, &ifr) < 0) { close(fd); return -1; }
	*ifindex = ifr.ifr_ifindex;

	if (ioctl(fd, SIOCGIFHWADDR, &ifr) < 0) { close(fd); return -1; }
	memcpy(mac, ifr.ifr_hwaddr.sa_data, 6);

	if (ioctl(fd, SIOCGIFADDR, &ifr) < 0) { close(fd); return -1; }
	*ip = ((struct sockaddr_in *)&ifr.ifr_addr)->sin_addr.s_addr;

	if (ioctl(fd, SIOCGIFNETMASK, &ifr) < 0) { close(fd); return -1; }
	*mask = ((struct sockaddr_in *)&ifr.ifr_netmask)->sin_addr.s_addr;

	close(fd);
	return 0;
}

static int open_arp_socket(int ifindex)
{
	int fd = socket(AF_PACKET, SOCK_RAW, htons(ETH_P_ARP));
	if (fd < 0) return -1;

	int flags = fcntl(fd, F_GETFL, 0);
	if (flags >= 0) fcntl(fd, F_SETFL, flags | O_NONBLOCK);

	struct sockaddr_ll sll;
	memset(&sll, 0, sizeof(sll));
	sll.sll_family   = AF_PACKET;
	sll.sll_protocol = htons(ETH_P_ARP);
	sll.sll_ifindex  = ifindex;
	if (bind(fd, (struct sockaddr *)&sll, sizeof(sll)) < 0) {
		close(fd);
		return -1;
	}
	return fd;
}

static void send_arp_request(int arp_fd, int ifindex,
                             const uint8_t src_mac[6], uint32_t src_ip,
                             uint32_t target_ip)
{
	if (arp_fd < 0 || target_ip == 0 || target_ip == src_ip) return;

	struct arp_eth_pkt pkt;
	memset(&pkt, 0, sizeof(pkt));
	memset(pkt.eth_dst, 0xff, 6);
	memcpy(pkt.eth_src, src_mac, 6);
	pkt.eth_type = htons(ETH_P_ARP);
	pkt.htype    = htons(1);
	pkt.ptype    = htons(0x0800);
	pkt.hlen     = 6;
	pkt.plen     = 4;
	pkt.oper     = htons(1); /* ARP Request */
	memcpy(pkt.sha, src_mac, 6);
	pkt.spa      = src_ip;
	pkt.tpa      = target_ip;

	struct sockaddr_ll sll;
	memset(&sll, 0, sizeof(sll));
	sll.sll_family  = AF_PACKET;
	sll.sll_ifindex = ifindex;
	sll.sll_halen   = 6;
	memset(sll.sll_addr, 0xff, 6);

	(void)sendto(arp_fd, &pkt, sizeof(pkt), 0,
	             (struct sockaddr *)&sll, sizeof(sll));
}

/* Send a tiny unicast mDNS UDP packet (port 5353) to nudge Android Wi-Fi out of Doze */
static void send_mdns_wake(int udp_fd, uint32_t target_ip)
{
	if (udp_fd < 0 || target_ip == 0) return;
	static const uint8_t mdns_hdr[12] = { 0,0, 0,0, 0,0, 0,0, 0,0, 0,0 };
	struct sockaddr_in dst;
	memset(&dst, 0, sizeof(dst));
	dst.sin_family      = AF_INET;
	dst.sin_port        = htons(5353);
	dst.sin_addr.s_addr = target_ip;
	(void)sendto(udp_fd, mdns_hdr, sizeof(mdns_hdr), 0,
	             (struct sockaddr *)&dst, sizeof(dst));
}

static void refresh_ips_from_proc_arp(struct presence_runtime *pr)
{
	FILE *f = fopen("/proc/net/arp", "r");
	if (!f) return;
	char line[256];
	/* skip header */
	if (!fgets(line, sizeof(line), f)) { fclose(f); return; }
	while (fgets(line, sizeof(line), f)) {
		char ip_s[32], hw_s[32], dev_s[32];
		unsigned int hwtype = 0, flags = 0;
		if (sscanf(line, "%31s 0x%x 0x%x %31s %*s %31s",
		           ip_s, &hwtype, &flags, hw_s, dev_s) != 5) {
			continue;
		}
		if (flags == 0) continue;
		uint8_t mac[6];
		if (md_parse_mac(hw_s, mac) != 0) continue;
		struct in_addr ina;
		if (inet_aton(ip_s, &ina) == 0) continue;
		for (int i = 0; i < pr->num_devs; i++) {
			if (memcmp(pr->devs[i].mac, mac, 6) == 0) {
				pr->devs[i].last_ip = ina.s_addr;
			}
		}
	}
	fclose(f);
}

/* One-shot LAN scanner (`fang-hwmon --scan-lan`): sweeps /24 and prints JSON array. */
static int run_lan_scan(void)
{
	int ifindex = 0;
	uint8_t local_mac[6];
	uint32_t local_ip = 0, local_mask = 0;
	if (get_iface_info(PRES_IFACE, &ifindex, local_mac, &local_ip, &local_mask) != 0) {
		printf("[]\n");
		return 0;
	}

	int arp_fd = open_arp_socket(ifindex);
	if (arp_fd < 0) {
		printf("[]\n");
		return 0;
	}

	struct { uint8_t mac[6]; uint32_t ip; } found[64];
	int nfound = 0;

	uint32_t net = ntohl(local_ip & local_mask);
	for (int host = 1; host <= 254; host++) {
		uint32_t tip = htonl(net | (uint32_t)host);
		send_arp_request(arp_fd, ifindex, local_mac, local_ip, tip);
		if ((host & 15) == 0) {
			usleep(25000);
		}
	}

	/* Collect ARP replies for 600ms */
	for (int round = 0; round < 12; round++) {
		struct arp_eth_pkt pkt;
		while (recv(arp_fd, &pkt, sizeof(pkt), 0) >= (ssize_t)sizeof(pkt)) {
			if (ntohs(pkt.eth_type) != ETH_P_ARP || ntohs(pkt.oper) != 2) continue;
			if (memcmp(pkt.sha, local_mac, 6) == 0) continue;
			int dup = 0;
			for (int i = 0; i < nfound; i++) {
				if (memcmp(found[i].mac, pkt.sha, 6) == 0) {
					found[i].ip = pkt.spa;
					dup = 1;
					break;
				}
			}
			if (!dup && nfound < 64) {
				memcpy(found[nfound].mac, pkt.sha, 6);
				found[nfound].ip = pkt.spa;
				nfound++;
			}
		}
		usleep(50000);
	}
	close(arp_fd);

	/* Also include any valid entries already in /proc/net/arp */
	FILE *f = fopen("/proc/net/arp", "r");
	if (f) {
		char line[256];
		if (fgets(line, sizeof(line), f)) {
			while (fgets(line, sizeof(line), f) && nfound < 64) {
				char ip_s[32], hw_s[32], dev_s[32];
				unsigned int hwtype = 0, flags = 0;
				if (sscanf(line, "%31s 0x%x 0x%x %31s %*s %31s",
				           ip_s, &hwtype, &flags, hw_s, dev_s) != 5) continue;
				if (flags == 0) continue;
				uint8_t mac[6];
				struct in_addr ina;
				if (md_parse_mac(hw_s, mac) != 0 || inet_aton(ip_s, &ina) == 0) continue;
				int dup = 0;
				for (int i = 0; i < nfound; i++) {
					if (memcmp(found[i].mac, mac, 6) == 0) { dup = 1; break; }
				}
				if (!dup) {
					memcpy(found[nfound].mac, mac, 6);
					found[nfound].ip = ina.s_addr;
					nfound++;
				}
			}
		}
		fclose(f);
	}

	printf("[");
	for (int i = 0; i < nfound; i++) {
		char mac_s[18], ip_s[INET_ADDRSTRLEN];
		md_format_mac(found[i].mac, mac_s);
		struct in_addr ina;
		ina.s_addr = found[i].ip;
		inet_ntop(AF_INET, &ina, ip_s, sizeof(ip_s));
		printf("%s{\"ip\":\"%s\",\"mac\":\"%s\"}", i ? "," : "", ip_s, mac_s);
	}
	printf("]\n");
	return 0;
}

static void presence_close_sockets(struct presence_runtime *pr)
{
	if (pr->arp_fd >= 0) { close(pr->arp_fd); pr->arp_fd = -1; }
	if (pr->udp_fd >= 0) { close(pr->udp_fd); pr->udp_fd = -1; }
}

static int md_is_effectively_enabled(const struct md_runtime *rt,
                                     const struct presence_runtime *pr)
{
	if (!rt->enabled) return 0;
	if (pr && pr->enable && pr->num_devs > 0) {
		return (pr->state == PRES_AWAY) ? 1 : 0;
	}
	return 1;
}

static int read_kv_file(const char *path, const char *key, char *out, size_t out_sz)
{
	FILE *f = fopen(path, "r");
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

static int read_camera_conf_int(const char *key, int def_val, int min_val, int max_val)
{
	char buf[32];
	if (read_kv_file(CONF_FILE, key, buf, sizeof(buf)) != 0 || buf[0] == '\0') {
		return def_val;
	}
	int v = atoi(buf);
	if (v < min_val) v = min_val;
	if (v > max_val) v = max_val;
	return v;
}

static int read_ae_gain(void)
{
	FILE *f = fopen("/proc/isp/ae/gain", "r");
	if (!f) return -1;
	char buf[32];
	if (!fgets(buf, sizeof(buf), f)) {
		fclose(f);
		return -1;
	}
	fclose(f);
	char *end = NULL;
	long val = strtol(buf, &end, 0);
	if (end == buf || val < 0) return -1;
	return (int)val;
}

static int read_md_conf_int(const char *key, int def_val, int min_val, int max_val)
{
	char buf[32];
	if (read_kv_file(MD_CONF_FILE, key, buf, sizeof(buf)) != 0 || buf[0] == '\0') {
		return def_val;
	}
	int v = atoi(buf);
	if (v < min_val) v = min_val;
	if (v > max_val) v = max_val;
	return v;
}

static void write_md_state(const struct md_runtime *rt,
                           const struct presence_runtime *pr,
                           time_t now)
{
	FILE *f = fopen(MD_STATE_TMP, "w");
	if (!f) return;

	int suppressed = (now < rt->suppress_until) ? 1 : 0;
	int eff_en = md_is_effectively_enabled(rt, pr);
	const char *pstate = "off";
	if (pr && pr->enable && pr->num_devs > 0) {
		pstate = (pr->state == PRES_HOME) ? "home" :
		         (pr->state == PRES_AWAY) ? "away" : "scanning";
	}

	fprintf(f,
	        "{\"enabled\":%d,\"effective_enabled\":%d,\"active_blocks\":%d,\"largest_cluster\":%d,"
	        "\"min_blocks\":%d,\"min_ticks\":%d,\"streak_ticks\":%d,"
	        "\"cluster_only\":%d,\"max_flash_pct\":%d,\"flash_rejected\":%d,"
	        "\"threshold\":%d,\"sensitivity\":%d,\"cooldown\":%d,"
	        "\"suppressed\":%d,\"event_count\":%u,"
	        "\"last_event_ts\":%ld,\"last_event_file\":\"%s\","
	        "\"reports\":[%u,%u,%u,%u,%u,%u],"
	        "\"mask\":[%u,%u,%u,%u,%u,%u],"
	        "\"presence\":{\"enable\":%d,\"state\":\"%s\",\"privacy\":%d,\"timeout\":%d,\"devices\":[",
	        rt->enabled, eff_en, rt->last_active_blocks, rt->last_largest_cluster,
	        rt->min_blocks, rt->min_ticks, rt->streak_ticks,
	        rt->cluster_only, rt->max_flash_pct, rt->last_flash_rejected,
	        rt->threshold, rt->sensitivity, rt->cooldown,
	        suppressed, rt->event_count,
	        (long)rt->last_trigger, rt->last_event_file,
	        rt->last_reports[0], rt->last_reports[1], rt->last_reports[2],
	        rt->last_reports[3], rt->last_reports[4], rt->last_reports[5],
	        rt->mask[0], rt->mask[1], rt->mask[2],
	        rt->mask[3], rt->mask[4], rt->mask[5],
	        pr ? pr->enable : 0, pstate,
	        pr ? pr->privacy_mode : 0, pr ? pr->timeout_min : 5);

	if (pr) {
		for (int i = 0; i < pr->num_devs; i++) {
			char mac_s[18], ip_s[INET_ADDRSTRLEN] = "";
			md_format_mac(pr->devs[i].mac, mac_s);
			if (pr->devs[i].last_ip != 0) {
				struct in_addr ina;
				ina.s_addr = pr->devs[i].last_ip;
				inet_ntop(AF_INET, &ina, ip_s, sizeof(ip_s));
			}
			long seen_ago = (pr->devs[i].last_seen > 0 && now >= pr->devs[i].last_seen)
			                ? (long)(now - pr->devs[i].last_seen) : -1;
			fprintf(f, "%s{\"mac\":\"%s\",\"label\":\"%s\",\"ip\":\"%s\",\"seen_ago\":%ld}",
			        i ? "," : "", mac_s, pr->devs[i].label, ip_s, seen_ago);
		}
	}
	fprintf(f, "]}}\n");
	fclose(f);
	rename(MD_STATE_TMP, MD_STATE_FILE);
}

static void apply_presence_from_conf(struct presence_runtime *pr)
{
	int was_stopped = pr->rtsp_stopped_by_privacy;
	struct presence_dev prev_devs[PRESENCE_MAX_DEVS];
	int prev_num = pr->num_devs;
	memcpy(prev_devs, pr->devs, sizeof(prev_devs));

	presence_close_sockets(pr);

	pr->enable       = read_md_conf_int("MD_PRESENCE_ENABLE", 0, 0, 1);
	pr->timeout_min  = read_md_conf_int("MD_PRESENCE_TIMEOUT", 5, 2, 30);
	pr->privacy_mode = read_md_conf_int("MD_PRESENCE_PRIVACY", 0, 0, 1);

	char dev_spec[384] = "";
	read_kv_file(MD_CONF_FILE, "MD_PRESENCE_DEVICES", dev_spec, sizeof(dev_spec));
	struct presence_dev_cfg cfgs[PRESENCE_MAX_DEVS];
	int n = md_parse_devices(dev_spec, cfgs, PRESENCE_MAX_DEVS);
	pr->num_devs = n;
	memset(pr->devs, 0, sizeof(pr->devs));
	for (int i = 0; i < n; i++) {
		memcpy(pr->devs[i].mac, cfgs[i].mac, 6);
		snprintf(pr->devs[i].label, PRESENCE_LABEL_LEN, "%s", cfgs[i].label);
		/* Preserve last_seen / last_ip across SIGHUP reload for unchanged MACs */
		for (int j = 0; j < prev_num; j++) {
			if (memcmp(prev_devs[j].mac, cfgs[i].mac, 6) == 0) {
				pr->devs[i].last_ip   = prev_devs[j].last_ip;
				pr->devs[i].last_seen = prev_devs[j].last_seen;
				break;
			}
		}
	}

	pr->start_time = time(NULL);
	pr->last_probe = 0;
	pr->sweep_host = 0;

	/* If presence/privacy was turned off while RTSP was stopped, restore RTSP! */
	if (was_stopped && (!pr->enable || !pr->privacy_mode || pr->num_devs == 0)) {
		char *cmd[] = { "/etc/scripts/20-rtsp-server", "start", NULL };
		run_cmd(cmd, 0);
		pr->rtsp_stopped_by_privacy = 0;
	}

	if (pr->enable && pr->num_devs > 0) {
		if (get_iface_info(PRES_IFACE, &pr->ifindex, pr->local_mac,
		                   &pr->local_ip, &pr->local_mask) == 0) {
			pr->arp_fd = open_arp_socket(pr->ifindex);
			pr->udp_fd = socket(AF_INET, SOCK_DGRAM, 0);
			if (pr->udp_fd >= 0) {
				int fl = fcntl(pr->udp_fd, F_GETFL, 0);
				if (fl >= 0) fcntl(pr->udp_fd, F_SETFL, fl | O_NONBLOCK);
			}
		}
		refresh_ips_from_proc_arp(pr);
		/* Kick off immediate /24 discovery sweep on enable/reload */
		pr->sweep_host = 1;
		if (pr->state == PRES_UNKNOWN) pr->state = PRES_UNKNOWN;
	} else {
		pr->state = PRES_UNKNOWN;
	}

	syslog(LOG_INFO, "Presence: %s (%d devices, timeout=%dm, privacy=%d)",
	       (pr->enable && pr->num_devs > 0) ? "enabled" : "disabled",
	       pr->num_devs, pr->timeout_min, pr->privacy_mode);
}

static void poll_presence(struct presence_runtime *pr, struct md_runtime *md)
{
	if (!pr->enable || pr->num_devs <= 0) return;

	time_t now = time(NULL);

	/* Re-open sockets if wlan0 came up after startup */
	if (pr->arp_fd < 0) {
		if (get_iface_info(PRES_IFACE, &pr->ifindex, pr->local_mac,
		                   &pr->local_ip, &pr->local_mask) == 0) {
			pr->arp_fd = open_arp_socket(pr->ifindex);
			if (pr->udp_fd < 0) {
				pr->udp_fd = socket(AF_INET, SOCK_DGRAM, 0);
				if (pr->udp_fd >= 0) {
					int fl = fcntl(pr->udp_fd, F_GETFL, 0);
					if (fl >= 0) fcntl(pr->udp_fd, F_SETFL, fl | O_NONBLOCK);
				}
			}
		}
		if (pr->arp_fd < 0) return;
	}

	/* 1. Drain any incoming ARP replies (non-blocking) */
	struct arp_eth_pkt pkt;
	while (recv(pr->arp_fd, &pkt, sizeof(pkt), 0) >= (ssize_t)sizeof(pkt)) {
		if (ntohs(pkt.eth_type) != ETH_P_ARP) continue;
		/* Accept both ARP reply (2) and gratuitous/probe request (1) from device MAC */
		uint16_t op = ntohs(pkt.oper);
		if (op != 1 && op != 2) continue;
		for (int i = 0; i < pr->num_devs; i++) {
			if (memcmp(pr->devs[i].mac, pkt.sha, 6) == 0) {
				pr->devs[i].last_seen = now;
				if (pkt.spa != 0) pr->devs[i].last_ip = pkt.spa;
			}
		}
	}

	/* 2. Continue gentle /24 ARP sweep (32 IPs per 500ms tick -> ~4s total, non-blocking) */
	if (pr->sweep_host >= 1 && pr->sweep_host <= 254) {
		uint32_t net = ntohl(pr->local_ip & pr->local_mask);
		int end = pr->sweep_host + PRES_SWEEP_BATCH - 1;
		if (end > 254) end = 254;
		for (int h = pr->sweep_host; h <= end; h++) {
			uint32_t tip = htonl(net | (uint32_t)h);
			send_arp_request(pr->arp_fd, pr->ifindex, pr->local_mac, pr->local_ip, tip);
		}
		pr->sweep_host = (end < 254) ? (end + 1) : 0;
	}

	/* 3. Periodic probe every 30s: direct mDNS wake + ARP to known IPs */
	if (pr->last_probe == 0 || (now - pr->last_probe) >= PRES_PROBE_INTERVAL) {
		pr->last_probe = now;
		refresh_ips_from_proc_arp(pr);
		int need_sweep = 0;
		for (int i = 0; i < pr->num_devs; i++) {
			if (pr->devs[i].last_ip != 0) {
				send_mdns_wake(pr->udp_fd, pr->devs[i].last_ip);
				send_arp_request(pr->arp_fd, pr->ifindex,
				                 pr->local_mac, pr->local_ip,
				                 pr->devs[i].last_ip);
			}
			if (pr->devs[i].last_ip == 0 ||
			    pr->devs[i].last_seen == 0 ||
			    (now - pr->devs[i].last_seen) >= 60) {
				need_sweep = 1;
			}
		}
		if (need_sweep && pr->sweep_host == 0) {
			pr->sweep_host = 1;
		}
	}

	/* 4. Evaluate Home / Away state transition */
	long ttl_sec = (long)pr->timeout_min * 60;
	int any_home = 0;
	const char *who = NULL;
	for (int i = 0; i < pr->num_devs; i++) {
		if (pr->devs[i].last_seen > 0 && (now - pr->devs[i].last_seen) <= ttl_sec) {
			any_home = 1;
			if (!who) who = pr->devs[i].label;
		}
	}

	enum pres_state next_state = pr->state;
	if (any_home) {
		next_state = PRES_HOME;
	} else if ((now - pr->start_time) >= 12) {
		/* Wait at least 12s after startup/reload for initial /24 sweep to finish */
		next_state = PRES_AWAY;
	}

	if (next_state != pr->state) {
		pr->state = next_state;
		if (next_state == PRES_HOME) {
			syslog(LOG_INFO, "Presence: HOME (%s detected) -> motion disarmed%s",
			       who ? who : "device",
			       pr->privacy_mode ? " + Privacy Mode (stopping RTSP)" : "");
			if (pr->privacy_mode && !pr->rtsp_stopped_by_privacy) {
				char *cmd[] = { "/etc/scripts/20-rtsp-server", "stop", NULL };
				run_cmd(cmd, 0);
				pr->rtsp_stopped_by_privacy = 1;
			}
		} else if (next_state == PRES_AWAY) {
			syslog(LOG_INFO, "Presence: AWAY (no trusted device for %dm) -> motion armed%s",
			       pr->timeout_min,
			       pr->rtsp_stopped_by_privacy ? " + restoring RTSP" : "");
			if (pr->rtsp_stopped_by_privacy) {
				char *cmd[] = { "/etc/scripts/20-rtsp-server", "start", NULL };
				run_cmd(cmd, 0);
				pr->rtsp_stopped_by_privacy = 0;
				md->suppress_until = now + 10;
			}
		}
		write_md_state(md, pr, now);
	}
}

static void apply_md_from_conf(struct md_runtime *rt, const struct presence_runtime *pr)
{
	rt->enabled       = read_md_conf_int("MD_ENABLE", 0, 0, 1);
	rt->sensitivity   = read_md_conf_int("MD_SENSITIVITY", 60, 1, 100);
	rt->threshold     = md_sensitivity_to_threshold(rt->sensitivity);
	rt->min_blocks    = read_md_conf_int("MD_MIN_BLOCKS", 4, 1, MD_GRID_BLOCKS);
	rt->min_ticks     = read_md_conf_int("MD_MIN_TICKS", 2, 1, 10);
	rt->cluster_only  = read_md_conf_int("MD_CLUSTER_ONLY", 1, 0, 1);
	rt->max_flash_pct = read_md_conf_int("MD_MAX_FLASH_PCT", 75, 0, 95);
	rt->streak_ticks  = 0;
	rt->last_flash_rejected = 0;
	rt->cooldown      = read_md_conf_int("MD_COOLDOWN", 15, 5, 300);
	rt->save_snapshot = read_md_conf_int("MD_SAVE_SNAPSHOT", 1, 0, 1);
	rt->max_snapshots = read_md_conf_int("MD_MAX_SNAPSHOTS", 50, 10, 500);

	char mask_str[128];
	memset(rt->mask, 0, sizeof(rt->mask));
	if (read_kv_file(MD_CONF_FILE, "MD_MASK", mask_str, sizeof(mask_str)) == 0) {
		md_parse_words(mask_str, rt->mask);
	}

	rt->webhook_url[0] = '\0';
	char wh_buf[256];
	if (read_kv_file(MD_CONF_FILE, "MD_WEBHOOK_URL", wh_buf, sizeof(wh_buf)) == 0 &&
	    wh_buf[0] != '\0') {
		char h[128], p[192];
		int port = 0;
		if (md_parse_http_url(wh_buf, h, sizeof(h), &port, p, sizeof(p)) == 0) {
			snprintf(rt->webhook_url, sizeof(rt->webhook_url), "%s", wh_buf);
		}
	}

	/* Ensure hardware MD engine is enabled and configure channel 2 */
	write_sysfs("/proc/isp/md/enable", "0x1\n");

	char thr_s[24];
	snprintf(thr_s, sizeof(thr_s), "0x%x\n", rt->threshold);
	write_sysfs("/proc/isp/md/2/threshold", thr_s);

	char mask_out[128];
	snprintf(mask_out, sizeof(mask_out),
	         "0x%x 0x%x 0x%x 0x%x 0x%x 0x%x\n",
	         rt->mask[0], rt->mask[1], rt->mask[2],
	         rt->mask[3], rt->mask[4], rt->mask[5]);
	write_sysfs("/proc/isp/md/2/block-masks", mask_out);

	if (rt->enabled && rt->save_snapshot) {
		mkdir(MD_SNAP_DIR, 0755);
	}

	/* Brief settle window after config change */
	rt->suppress_until = time(NULL) + 2;
	write_md_state(rt, pr, time(NULL));

	syslog(LOG_INFO,
	       "Motion: %s (sens=%d thr=0x%x min_blocks=%d min_ticks=%d cluster=%d flash=%d%% cooldown=%ds snap=%d max=%d)",
	       rt->enabled ? "enabled" : "disabled",
	       rt->sensitivity, rt->threshold, rt->min_blocks,
	       rt->min_ticks, rt->cluster_only, rt->max_flash_pct,
	       rt->cooldown, rt->save_snapshot, rt->max_snapshots);
}

static int cmp_str_ptr(const void *a, const void *b)
{
	const char *sa = *(const char *const *)a;
	const char *sb = *(const char *const *)b;
	return strcmp(sa, sb);
}

static void md_prune_snapshots(int max_keep)
{
	DIR *d = opendir(MD_SNAP_DIR);
	if (!d) return;

	char **names = NULL;
	size_t count = 0;
	size_t cap = 0;

	struct dirent *de;
	while ((de = readdir(d)) != NULL) {
		if (!md_is_valid_snap_name(de->d_name)) continue;
		if (count == cap) {
			size_t ncap = cap ? cap * 2 : 64;
			char **tmp = realloc(names, ncap * sizeof(char *));
			if (!tmp) break;
			names = tmp;
			cap = ncap;
		}
		names[count] = strdup(de->d_name);
		if (names[count]) count++;
	}
	closedir(d);

	if (count > (size_t)max_keep) {
		qsort(names, count, sizeof(char *), cmp_str_ptr);
		size_t to_delete = count - (size_t)max_keep;
		for (size_t i = 0; i < to_delete; i++) {
			char full[128];
			snprintf(full, sizeof(full), "%s/%s", MD_SNAP_DIR, names[i]);
			unlink(full);
		}
		/* Compact events.idx so deleted snapshots don't accumulate */
		FILE *in = fopen(MD_SNAP_IDX, "r");
		if (in) {
			FILE *out = fopen(MD_SNAP_IDX_TMP, "w");
			if (out) {
				char line[256];
				while (fgets(line, sizeof(line), in)) {
					char *sep = strchr(line, '|');
					if (!sep) continue;
					size_t flen = (size_t)(sep - line);
					if (flen == 0 || flen >= 40) continue;
					char fn[40];
					memcpy(fn, line, flen);
					fn[flen] = '\0';
					char full[128];
					snprintf(full, sizeof(full), "%s/%s", MD_SNAP_DIR, fn);
					if (access(full, F_OK) == 0) {
						fputs(line, out);
					}
				}
				fclose(out);
				rename(MD_SNAP_IDX_TMP, MD_SNAP_IDX);
			}
			fclose(in);
		}
	}

	for (size_t i = 0; i < count; i++) {
		free(names[i]);
	}
	free(names);
}

static pid_t read_rtsp_pid(void)
{
	FILE *f = fopen(RTSP_PID_FILE, "r");
	if (!f) return -1;
	int pid = 0;
	if (fscanf(f, "%d", &pid) != 1 || pid <= 1) {
		fclose(f);
		return -1;
	}
	fclose(f);
	if (kill((pid_t)pid, 0) != 0) return -1;
	return (pid_t)pid;
}

static void md_start_snapshot(struct md_runtime *rt, time_t now, int active_blocks)
{
	/* Clear stale snapshot lock (>10s) matching snapshot.cgi */
	struct stat st;
	if (stat(SNAP_LOCK_DIR, &st) == 0 && (now - st.st_mtime) > 10) {
		rmdir(SNAP_LOCK_DIR);
	}

	rt->snap_own_lock = 0;
	if (mkdir(SNAP_LOCK_DIR, 0700) == 0) {
		rt->snap_own_lock = 1;
		pid_t rpid = read_rtsp_pid();
		if (rpid > 1) {
			int fd = open(SNAP_REQ_FILE, O_WRONLY | O_CREAT | O_TRUNC, 0644);
			if (fd >= 0) close(fd);
			kill(rpid, SIGUSR1);
		} else {
			rmdir(SNAP_LOCK_DIR);
			rt->snap_own_lock = 0;
			return;
		}
	}
	/* If another client holds SNAP_LOCK_DIR, wait and share its fresh preview.jpg */
	rt->snap_pending  = 1;
	rt->snap_deadline = now + 3;
	rt->snap_ts       = now;
	rt->snap_blocks   = active_blocks;
	for (int i = 0; i < MD_WORDS; i++) {
		rt->snap_reports[i] = rt->last_reports[i] & ~rt->mask[i];
		rt->snap_mask[i]    = rt->mask[i];
	}
}

static int copy_jpeg_atomic(const char *src, const char *dst)
{
	int in_fd = open(src, O_RDONLY);
	if (in_fd < 0) return -1;

	unsigned char buf[4096];
	ssize_t n = read(in_fd, buf, sizeof(buf));
	if (n < 64 || buf[0] != 0xff || buf[1] != 0xd8) {
		close(in_fd);
		return -1;
	}

	char tmp[160];
	snprintf(tmp, sizeof(tmp), "%s.tmp", dst);
	int out_fd = open(tmp, O_WRONLY | O_CREAT | O_TRUNC, 0644);
	if (out_fd < 0) {
		close(in_fd);
		return -1;
	}

	int ok = 1;
	while (n > 0) {
		ssize_t off = 0;
		while (off < n) {
			ssize_t w = write(out_fd, buf + off, (size_t)(n - off));
			if (w <= 0) {
				ok = 0;
				break;
			}
			off += w;
		}
		if (!ok) break;
		n = read(in_fd, buf, sizeof(buf));
	}
	close(in_fd);
	close(out_fd);

	if (!ok) {
		unlink(tmp);
		return -1;
	}
	if (rename(tmp, dst) != 0) {
		unlink(tmp);
		return -1;
	}
	return 0;
}

static void read_camera_hostname(char *out, size_t out_sz)
{
	snprintf(out, out_sz, "XiaoFang");
	FILE *f = fopen("/etc/hostname", "r");
	if (!f) return;
	char buf[64];
	if (fgets(buf, sizeof(buf), f)) {
		buf[strcspn(buf, "\r\n")] = '\0';
		size_t j = 0;
		for (size_t i = 0; buf[i] && j + 1 < out_sz; i++) {
			char c = buf[i];
			if ((c >= '0' && c <= '9') || (c >= 'A' && c <= 'Z') ||
			    (c >= 'a' && c <= 'z') || c == '-' || c == '_') {
				out[j++] = c;
			}
		}
		if (j > 0) out[j] = '\0';
	}
	fclose(f);
}

/* Synchronous HTTP/1.1 POST JSON webhook with 3s connect/IO timeout.
 * Returns HTTP status code (e.g. 200, 204) on success, or -1 on error. */
static int send_http_webhook(const char *url, const char *event_name,
                             int blocks, time_t ts, const char *snapshot)
{
	char host[128], path[192];
	int port = 80;
	if (md_parse_http_url(url, host, sizeof(host), &port, path, sizeof(path)) != 0) {
		return -1;
	}

	char port_s[16];
	snprintf(port_s, sizeof(port_s), "%d", port);

	struct addrinfo hints, *res = NULL;
	memset(&hints, 0, sizeof(hints));
	hints.ai_family   = AF_INET;
	hints.ai_socktype = SOCK_STREAM;
	if (getaddrinfo(host, port_s, &hints, &res) != 0 || !res) {
		return -1;
	}

	int fd = socket(res->ai_family, res->ai_socktype, res->ai_protocol);
	if (fd < 0) {
		freeaddrinfo(res);
		return -1;
	}

	struct timeval tv;
	tv.tv_sec  = 3;
	tv.tv_usec = 0;
	setsockopt(fd, SOL_SOCKET, SO_SNDTIMEO, &tv, sizeof(tv));
	setsockopt(fd, SOL_SOCKET, SO_RCVTIMEO, &tv, sizeof(tv));

	if (connect(fd, res->ai_addr, res->ai_addrlen) != 0) {
		close(fd);
		freeaddrinfo(res);
		return -1;
	}
	freeaddrinfo(res);

	char cam[48];
	read_camera_hostname(cam, sizeof(cam));

	char body[256];
	int blen = snprintf(body, sizeof(body),
	                    "{\"event\":\"%s\",\"camera\":\"%s\",\"blocks\":%d,"
	                    "\"timestamp\":%ld,\"snapshot\":\"%s\"}",
	                    event_name ? event_name : "motion",
	                    cam, blocks, (long)ts,
	                    snapshot ? snapshot : "");

	char req[768];
	int rlen = snprintf(req, sizeof(req),
	                    "POST %s HTTP/1.1\r\n"
	                    "Host: %s:%d\r\n"
	                    "User-Agent: XiaoFang-SecureOS/1.0\r\n"
	                    "Content-Type: application/json\r\n"
	                    "Content-Length: %d\r\n"
	                    "Connection: close\r\n"
	                    "\r\n%s",
	                    path, host, port, blen, body);

	ssize_t off = 0;
	while (off < rlen) {
		ssize_t w = send(fd, req + off, (size_t)(rlen - off), MSG_NOSIGNAL);
		if (w <= 0) {
			close(fd);
			return -1;
		}
		off += w;
	}

	char resp[128];
	ssize_t rn = recv(fd, resp, sizeof(resp) - 1, 0);
	close(fd);
	if (rn <= 0) return -1;
	resp[rn] = '\0';

	int code = -1;
	if (sscanf(resp, "HTTP/%*d.%*d %d", &code) != 1) {
		return -1;
	}
	return code;
}

/* Non-blocking double-fork webhook dispatch (0 zombies, never stalls 500ms loop). */
static void fire_webhook_async(const char *url, const char *event_name,
                               int blocks, time_t ts, const char *snapshot)
{
	if (!url || url[0] == '\0') return;
	pid_t p1 = fork();
	if (p1 < 0) return;
	if (p1 == 0) {
		pid_t p2 = fork();
		if (p2 == 0) {
			int code = send_http_webhook(url, event_name, blocks, ts, snapshot);
			if (code >= 200 && code < 300) {
				syslog(LOG_INFO, "Motion webhook delivered (HTTP %d)", code);
			} else {
				syslog(LOG_WARNING, "Motion webhook failed (status=%d)", code);
			}
			_exit(0);
		}
		_exit(0);
	}
	(void)waitpid(p1, NULL, 0);
}

static int run_test_webhook(const char *arg_url)
{
	char url[256] = "";
	if (arg_url && arg_url[0] != '\0') {
		snprintf(url, sizeof(url), "%s", arg_url);
	} else {
		read_kv_file(MD_CONF_FILE, "MD_WEBHOOK_URL", url, sizeof(url));
	}
	if (url[0] == '\0') {
		printf("{\"ok\":false,\"status\":0,\"error\":\"No webhook URL configured\"}\n");
		return 0;
	}
	char h[128], p[192];
	int port = 0;
	if (md_parse_http_url(url, h, sizeof(h), &port, p, sizeof(p)) != 0) {
		printf("{\"ok\":false,\"status\":0,\"error\":\"Invalid URL (must start with http://)\"}\n");
		return 0;
	}
	int code = send_http_webhook(url, "test", 0, time(NULL), "");
	if (code >= 200 && code < 300) {
		printf("{\"ok\":true,\"status\":%d}\n", code);
	} else if (code > 0) {
		printf("{\"ok\":false,\"status\":%d,\"error\":\"Server returned HTTP %d\"}\n", code, code);
	} else {
		printf("{\"ok\":false,\"status\":0,\"error\":\"Connection failed or timed out (3s)\"}\n");
	}
	return 0;
}

static void md_log_event(time_t ts, int blocks, const char *filename)
{
	struct tm tm_buf;
	char tstr[32] = "1970-01-01 00:00:00";
	if (localtime_r(&ts, &tm_buf)) {
		strftime(tstr, sizeof(tstr), "%Y-%m-%d %H:%M:%S", &tm_buf);
	}
	FILE *f = fopen(MD_EVENTS_LOG, "a");
	if (f) {
		fprintf(f, "%s|%d|%s\n", tstr, blocks, filename ? filename : "");
		fclose(f);
	}
}

static void md_record_snap_idx(const char *fname,
                               const uint32_t reports[MD_WORDS],
                               const uint32_t mask[MD_WORDS])
{
	FILE *f = fopen(MD_SNAP_IDX, "a");
	if (!f) return;
	fprintf(f, "%s|%x %x %x %x %x %x|%x %x %x %x %x %x\n",
	        fname,
	        reports[0], reports[1], reports[2], reports[3], reports[4], reports[5],
	        mask[0], mask[1], mask[2], mask[3], mask[4], mask[5]);
	fclose(f);
}

static void md_finish_snapshot(struct md_runtime *rt,
                               const struct presence_runtime *pr,
                               time_t now)
{
	if (!rt->snap_pending) return;

	/* Still waiting for RTSP server to finish hardware MJPEG capture? */
	if (access(SNAP_REQ_FILE, F_OK) == 0 && now < rt->snap_deadline) {
		return;
	}

	if (rt->snap_own_lock) {
		rmdir(SNAP_LOCK_DIR);
		rt->snap_own_lock = 0;
	}
	rt->snap_pending = 0;

	mkdir(MD_SNAP_DIR, 0755);

	struct tm tm_buf;
	char fname[40];
	if (localtime_r(&rt->snap_ts, &tm_buf)) {
		snprintf(fname, sizeof(fname), "%04d%02d%02d_%02d%02d%02d_b%02d.jpg",
		         tm_buf.tm_year + 1900, tm_buf.tm_mon + 1, tm_buf.tm_mday,
		         tm_buf.tm_hour, tm_buf.tm_min, tm_buf.tm_sec,
		         rt->snap_blocks);
	} else {
		snprintf(fname, sizeof(fname), "19700101_000000_b%02d.jpg", rt->snap_blocks);
	}

	char dst[128];
	snprintf(dst, sizeof(dst), "%s/%s", MD_SNAP_DIR, fname);
	if (copy_jpeg_atomic(SNAP_PREVIEW, dst) == 0) {
		snprintf(rt->last_event_file, sizeof(rt->last_event_file), "%s", fname);
		md_record_snap_idx(fname, rt->snap_reports, rt->snap_mask);
		md_prune_snapshots(rt->max_snapshots);
		md_log_event(rt->snap_ts, rt->snap_blocks, fname);
		write_md_state(rt, pr, now);
		fire_webhook_async(rt->webhook_url, "motion", rt->snap_blocks, rt->snap_ts, fname);
	} else {
		syslog(LOG_WARNING, "Motion: failed to save snapshot %s", dst);
		fire_webhook_async(rt->webhook_url, "motion", rt->snap_blocks, rt->snap_ts, "");
	}
}

static void poll_motion(struct md_runtime *rt,
                        const struct presence_runtime *pr,
                        int tick)
{
	time_t now = time(NULL);

	if (rt->snap_pending) {
		md_finish_snapshot(rt, pr, now);
	}

	int eff_en = md_is_effectively_enabled(rt, pr);

	/* When disarmed/paused, sample once per second for live Web UI tuning preview */
	if (!eff_en && (tick % 2) != 0) {
		return;
	}

	char buf[128];
	FILE *f = fopen("/proc/isp/md/2/block-reports", "r");
	if (!f) return;
	if (!fgets(buf, sizeof(buf), f)) {
		fclose(f);
		return;
	}
	fclose(f);

	uint32_t reports[MD_WORDS];
	if (md_parse_words(buf, reports) != 0) {
		return;
	}

	int active = md_popcount_reports(reports, rt->mask);
	int cluster = md_largest_cluster(reports, rt->mask);
	int monitored = md_monitored_blocks(rt->mask);
	int is_flash = md_is_global_flash(active, monitored, rt->max_flash_pct);
	int score = rt->cluster_only ? cluster : active;

	int changed = (active != rt->last_active_blocks) ||
	              (cluster != rt->last_largest_cluster) ||
	              (is_flash != rt->last_flash_rejected) ||
	              (memcmp(reports, rt->last_reports, sizeof(reports)) != 0);
	rt->last_active_blocks = active;
	rt->last_largest_cluster = cluster;
	rt->last_flash_rejected = is_flash;
	memcpy(rt->last_reports, reports, sizeof(reports));

	if (eff_en && now >= rt->suppress_until) {
		if (!is_flash && score >= rt->min_blocks) {
			rt->streak_ticks++;
		} else {
			rt->streak_ticks = 0;
		}
	} else {
		rt->streak_ticks = 0;
	}

	int triggered = 0;
	if (eff_en &&
	    now >= rt->suppress_until &&
	    rt->streak_ticks >= rt->min_ticks &&
	    (rt->last_trigger == 0 || (now - rt->last_trigger) >= rt->cooldown)) {
		triggered = 1;
		rt->streak_ticks = 0;
		rt->last_trigger = now;
		rt->event_count++;
		syslog(LOG_INFO, "Motion detected: %d blocks (cluster=%d, min=%d, ticks=%d, thr=0x%x)",
		       active, cluster, rt->min_blocks, rt->min_ticks, rt->threshold);

		if (rt->save_snapshot && !rt->snap_pending) {
			md_start_snapshot(rt, now, active);
		} else if (!rt->save_snapshot) {
			md_log_event(now, active, "");
			fire_webhook_async(rt->webhook_url, "motion", active, now, "");
		}
	}

	if (triggered || changed || (now - rt->last_state_write) >= 2) {
		rt->last_state_write = now;
		write_md_state(rt, pr, now);
	}
}

int main(int argc, char **argv)
{
	int enable_ir = 1;
	for (int i = 1; i < argc; i++) {
		if (strcmp(argv[i], "--no-ir") == 0) {
			enable_ir = 0;
		} else if (strcmp(argv[i], "--apply-osd") == 0) {
			return apply_osd_from_conf(NULL);
		} else if (strcmp(argv[i], "--scan-lan") == 0) {
			return run_lan_scan();
		} else if (strcmp(argv[i], "--test-webhook") == 0) {
			return run_test_webhook((i + 1 < argc) ? argv[i + 1] : NULL);
		} else if (strcmp(argv[i], "-h") == 0 || strcmp(argv[i], "--help") == 0) {
			printf("Usage: fang-hwmon [--no-ir | --apply-osd | --scan-lan | --test-webhook [URL]]\n");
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
	int ir_target_state = -1;
	int ir_debounce = 0;
	int ir_night_gain = read_camera_conf_int("IR_NIGHT_GAIN", IR_NIGHT_GAIN_DEF, 500, 6100);
	int ir_day_gain   = read_camera_conf_int("IR_DAY_GAIN", IR_DAY_GAIN_DEF, 200, 5500);
	if (ir_day_gain > ir_night_gain - 300) ir_day_gain = ir_night_gain - 300;
	time_t ir_last_gain_day_ts = 0;
	time_t ir_gain_exit_lock_until = 0;
	struct osd_runtime osd_rt;
	apply_osd_from_conf(&osd_rt);
	struct presence_runtime pres_rt;
	memset(&pres_rt, 0, sizeof(pres_rt));
	pres_rt.arp_fd = -1;
	pres_rt.udp_fd = -1;
	apply_presence_from_conf(&pres_rt);
	struct md_runtime md_rt;
	memset(&md_rt, 0, sizeof(md_rt));
	apply_md_from_conf(&md_rt, &pres_rt);

	/* Run initial IR check on tick 2 (1s after startup, matching legacy sleep 1) */
	while (g_running) {
		int do_reload = 0;
		if (g_reload) {
			g_reload = 0;
			do_reload = 1;
			ir_night_gain = read_camera_conf_int("IR_NIGHT_GAIN", IR_NIGHT_GAIN_DEF, 500, 6100);
			ir_day_gain   = read_camera_conf_int("IR_DAY_GAIN", IR_DAY_GAIN_DEF, 200, 5500);
			if (ir_day_gain > ir_night_gain - 300) ir_day_gain = ir_night_gain - 300;
			apply_osd_from_conf(&osd_rt);
			apply_presence_from_conf(&pres_rt);
			apply_md_from_conf(&md_rt, &pres_rt);
		}

		/* 0. Local-time OSD clock update (1x/sec, zero fork/exec) */
		update_osd_clock(&osd_rt);

		/* 0a. Auto-Presence (Home/Away via raw ARP + mDNS, non-blocking) */
		poll_presence(&pres_rt, &md_rt);

		/* 0b. Hardware Motion Detection poll (channel 2, non-blocking) */
		poll_motion(&md_rt, &pres_rt, tick);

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
					md_rt.suppress_until = time(NULL) + MD_IR_SUPPRESS_SEC;
					ir_cur = IR_STATE_FORCE_DAY;
				}
				ir_debounce = 0;
			} else if (strcmp(ir_mode, "night") == 0) {
				if (ir_cur != IR_STATE_FORCE_NIGHT) {
					apply_night_profile();
					md_rt.suppress_until = time(NULL) + MD_IR_SUPPRESS_SEC;
					ir_cur = IR_STATE_FORCE_NIGHT;
				}
				ir_debounce = 0;
			} else if (strcmp(ir_mode, "ldr") == 0) {
				/* Legacy pure-LDR automatic mode (IR_MODE=ldr) */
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
						md_rt.suppress_until = time(NULL) + MD_IR_SUPPRESS_SEC;
					} else if (ldr_state != ir_cur) {
						if (ldr == ir_target_ldr) {
							ir_debounce++;
							if (ir_debounce >= IR_DEBOUNCE) {
								ir_cur = ldr_state;
								ir_debounce = 0;
								if (ir_cur == IR_STATE_DAY) apply_day_profile();
								else apply_night_profile();
								md_rt.suppress_until = time(NULL) + MD_IR_SUPPRESS_SEC;
							}
						} else {
							ir_target_ldr = ldr;
							ir_debounce = 1;
						}
					} else {
						ir_debounce = 0;
					}
				}
			} else {
				/* Smart Auto mode (IR_MODE=auto): ISP AE gain + LDR with hysteresis */
				time_t now = time(NULL);
				int ldr = read_ldr_value();
				int ae_gain = read_ae_gain();
				if (ir_cur == IR_STATE_UNKNOWN ||
				    ir_cur == IR_STATE_FORCE_DAY ||
				    ir_cur == IR_STATE_FORCE_NIGHT) {
					int init_day = (ae_gain >= 0) ? (ae_gain < ir_night_gain) : (ldr == 1);
					ir_cur = init_day ? IR_STATE_DAY : IR_STATE_NIGHT;
					ir_debounce = 0;
					ir_target_state = -1;
					if (ir_cur == IR_STATE_DAY) apply_day_profile();
					else apply_night_profile();
					md_rt.suppress_until = now + MD_IR_SUPPRESS_SEC;
					syslog(LOG_INFO, "IR-Control: Smart Auto init -> %s (gain=%d, ldr=%d, night>=%d, day<=%d)",
					       init_day ? "DAY" : "NIGHT", ae_gain, ldr, ir_night_gain, ir_day_gain);
				} else {
					int is_night = (ir_cur == IR_STATE_NIGHT);
					int blocked = (now < ir_gain_exit_lock_until) ? 1 : 0;
					int want_day = md_eval_smart_ir_target(is_night, ldr, ae_gain,
					                                       ir_night_gain, ir_day_gain, blocked);
					enum ir_state target = (want_day == 1) ? IR_STATE_DAY :
					                       (want_day == 0) ? IR_STATE_NIGHT : ir_cur;
					if (target != ir_cur) {
						if ((int)target == ir_target_state) {
							ir_debounce++;
							if (ir_debounce >= 3) {
								ir_cur = target;
								ir_debounce = 0;
								ir_target_state = -1;
								md_rt.suppress_until = now + MD_IR_SUPPRESS_SEC;
								if (ir_cur == IR_STATE_DAY) {
									apply_day_profile();
									syslog(LOG_INFO, "IR-Control: Smart Auto -> DAY (gain=%d, ldr=%d)",
									       ae_gain, ldr);
									if (ldr != 1) {
										ir_last_gain_day_ts = now;
									}
								} else {
									apply_night_profile();
									if (ir_last_gain_day_ts > 0 && (now - ir_last_gain_day_ts) <= 20) {
										ir_gain_exit_lock_until = now + 300;
										syslog(LOG_WARNING,
										       "IR-Control: bounced back to NIGHT in %lds (gain=%d) -> locking gain-exit for 5m",
										       (long)(now - ir_last_gain_day_ts), ae_gain);
									} else {
										syslog(LOG_INFO, "IR-Control: Smart Auto -> NIGHT (gain=%d, ldr=%d)",
										       ae_gain, ldr);
									}
								}
							}
						} else {
							ir_target_state = (int)target;
							ir_debounce = 1;
						}
					} else {
						ir_debounce = 0;
						ir_target_state = -1;
					}
				}
			}
		}

		tick++;
		if (g_running) {
			usleep(TICK_US);
		}
	}

	presence_close_sockets(&pres_rt);
	unlink(PID_FILE);
	syslog(LOG_INFO, "Stopped cleanly");
	closelog();
	return 0;
}
