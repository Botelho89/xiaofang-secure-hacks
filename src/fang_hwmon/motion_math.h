#ifndef FANG_HWMON_MOTION_MATH_H
#define FANG_HWMON_MOTION_MATH_H

#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define MD_WORDS 6
#define MD_GRID_COLS 16
#define MD_GRID_ROWS 12
#define MD_GRID_BLOCKS (MD_GRID_COLS * MD_GRID_ROWS)

#define MD_THRESH_MIN 0x10 /* 16: highest sensitivity (100) */
#define MD_THRESH_MAX 0xa0 /* 160: lowest sensitivity (1)   */

#define IR_NIGHT_GAIN_DEF 4500 /* calibrated: light ON=2896, OFF=6144 */
#define IR_DAY_GAIN_DEF   3400

#define PRESENCE_MAX_DEVS  6
#define PRESENCE_LABEL_LEN 24

struct presence_dev_cfg {
	uint8_t mac[6];
	char    label[PRESENCE_LABEL_LEN];
};

/* Map user-friendly sensitivity (1..100) to SN98600 ISP MD threshold (0xa0..0x10).
 * Higher sensitivity => lower hardware threshold. */
static inline int md_sensitivity_to_threshold(int sens)
{
	if (sens < 1) sens = 1;
	if (sens > 100) sens = 100;
	return MD_THRESH_MAX - ((sens - 1) * (MD_THRESH_MAX - MD_THRESH_MIN)) / 99;
}

/* Parse 6 whitespace-separated hex/unsigned 32-bit integers from procfs or conf.
 * Returns 0 on success (all 6 words parsed), -1 otherwise (out zeroed). */
static inline int md_parse_words(const char *s, uint32_t out[MD_WORDS])
{
	memset(out, 0, sizeof(uint32_t) * MD_WORDS);
	if (!s) return -1;

	unsigned int tmp[MD_WORDS];
	int n = sscanf(s, "%x %x %x %x %x %x",
	               &tmp[0], &tmp[1], &tmp[2], &tmp[3], &tmp[4], &tmp[5]);
	if (n != MD_WORDS) {
		return -1;
	}
	for (int i = 0; i < MD_WORDS; i++) {
		out[i] = (uint32_t)tmp[i];
	}
	return 0;
}

/* Count active (unmasked) motion blocks across the 16x12 hardware grid (192 bits).
 * Hardware block-masks uses 1 = ignored/masked, 0 = monitored. */
static inline int md_popcount_reports(const uint32_t reports[MD_WORDS],
                                      const uint32_t mask[MD_WORDS])
{
	int total = 0;
	for (int i = 0; i < MD_WORDS; i++) {
		uint32_t v = reports[i] & ~mask[i];
		total += __builtin_popcount(v);
	}
	return total;
}

/* Count monitored (unmasked) blocks in the 16x12 grid (0..192). */
static inline int md_monitored_blocks(const uint32_t mask[MD_WORDS])
{
	int masked = 0;
	for (int i = 0; i < MD_WORDS; i++) {
		masked += __builtin_popcount(mask[i]);
	}
	return MD_GRID_BLOCKS - masked;
}

/* Find the largest 4-connected contiguous cluster of active unmasked blocks
 * on the 16x12 grid. Filters out scattered single-block sensor noise. */
static inline int md_largest_cluster(const uint32_t reports[MD_WORDS],
                                     const uint32_t mask[MD_WORDS])
{
	uint8_t active[MD_GRID_BLOCKS];
	uint8_t visited[MD_GRID_BLOCKS];
	uint8_t queue[MD_GRID_BLOCKS];

	int any = 0;
	for (int i = 0; i < MD_GRID_BLOCKS; i++) {
		uint32_t v = reports[i >> 5] & ~mask[i >> 5];
		active[i] = (uint8_t)((v >> (i & 31)) & 1u);
		visited[i] = 0;
		any |= active[i];
	}
	if (!any) return 0;

	int best = 0;
	for (int i = 0; i < MD_GRID_BLOCKS; i++) {
		if (!active[i] || visited[i]) continue;
		int head = 0, tail = 0;
		queue[tail++] = (uint8_t)i;
		visited[i] = 1;

		while (head < tail) {
			int cur = queue[head++];
			int r = cur / MD_GRID_COLS;
			int c = cur % MD_GRID_COLS;
			const int dr[4] = { -1, 1, 0, 0 };
			const int dc[4] = { 0, 0, -1, 1 };
			for (int d = 0; d < 4; d++) {
				int nr = r + dr[d];
				int nc = c + dc[d];
				if (nr < 0 || nr >= MD_GRID_ROWS || nc < 0 || nc >= MD_GRID_COLS) continue;
				int ni = nr * MD_GRID_COLS + nc;
				if (active[ni] && !visited[ni]) {
					visited[ni] = 1;
					queue[tail++] = (uint8_t)ni;
				}
			}
		}
		if (tail > best) best = tail;
	}
	return best;
}

/* Reject sudden whole-scene brightness/AE/cloud flashes when >= max_pct% of
 * monitored blocks light up simultaneously (only when monitored >= 8 blocks). */
static inline int md_is_global_flash(int active_blocks, int monitored_blocks, int max_pct)
{
	if (max_pct <= 0 || max_pct >= 100 || monitored_blocks < 8) return 0;
	return (active_blocks * 100 >= monitored_blocks * max_pct) ? 1 : 0;
}

/* Validate motion snapshot filename: YYYYMMDD_HHMMSS_bNNN.jpg */
static inline int md_is_valid_snap_name(const char *name)
{
	if (!name) return 0;
	size_t len = strlen(name);
	if (len < 22 || len > 25) return 0;
	/* YYYYMMDD_HHMMSS_b */
	for (int i = 0; i < 8; i++) {
		if (name[i] < '0' || name[i] > '9') return 0;
	}
	if (name[8] != '_') return 0;
	for (int i = 9; i < 15; i++) {
		if (name[i] < '0' || name[i] > '9') return 0;
	}
	if (name[15] != '_' || name[16] != 'b') return 0;
	size_t i = 17;
	int digits = 0;
	while (i < len && name[i] >= '0' && name[i] <= '9') {
		digits++;
		i++;
	}
	if (digits < 1 || digits > 3) return 0;
	return strcmp(name + i, ".jpg") == 0;
}

/* Parse "aa:bb:cc:dd:ee:ff" (case-insensitive) into 6 bytes.
 * Rejects malformed strings, all-zero (00:..:00), and broadcast (ff:..:ff). */
static inline int md_parse_mac(const char *s, uint8_t out[6])
{
	if (!s || strlen(s) != 17) return -1;
	unsigned int b[6];
	for (int i = 0; i < 6; i++) {
		char c1 = s[i * 3];
		char c2 = s[i * 3 + 1];
		int v1 = (c1 >= '0' && c1 <= '9') ? (c1 - '0') :
		         (c1 >= 'a' && c1 <= 'f') ? (c1 - 'a' + 10) :
		         (c1 >= 'A' && c1 <= 'F') ? (c1 - 'A' + 10) : -1;
		int v2 = (c2 >= '0' && c2 <= '9') ? (c2 - '0') :
		         (c2 >= 'a' && c2 <= 'f') ? (c2 - 'a' + 10) :
		         (c2 >= 'A' && c2 <= 'F') ? (c2 - 'A' + 10) : -1;
		if (v1 < 0 || v2 < 0) return -1;
		if (i < 5 && s[i * 3 + 2] != ':') return -1;
		b[i] = (unsigned int)((v1 << 4) | v2);
	}
	int all_zero = 1, all_ff = 1;
	for (int i = 0; i < 6; i++) {
		out[i] = (uint8_t)b[i];
		if (out[i] != 0x00) all_zero = 0;
		if (out[i] != 0xff) all_ff = 0;
	}
	if (all_zero || all_ff) return -1;
	return 0;
}

static inline void md_format_mac(const uint8_t mac[6], char out[18])
{
	snprintf(out, 18, "%02x:%02x:%02x:%02x:%02x:%02x",
	         mac[0], mac[1], mac[2], mac[3], mac[4], mac[5]);
}

/* Parse comma-separated "aa:bb:cc:dd:ee:ff=Label" entries into devs[].
 * Deduplicates by MAC and sanitizes labels to [A-Za-z0-9 _-]. */
static inline int md_parse_devices(const char *spec,
                                   struct presence_dev_cfg *devs,
                                   int max_devs)
{
	if (!spec || !devs || max_devs <= 0) return 0;
	int count = 0;
	const char *p = spec;
	while (*p && count < max_devs) {
		while (*p == ' ' || *p == ',' || *p == '\t') p++;
		if (!*p) break;
		const char *end = p;
		while (*end && *end != ',') end++;

		const char *eq = p;
		while (eq < end && *eq != '=') eq++;

		size_t mlen = (size_t)(eq - p);
		if (mlen == 17) {
			char mac_s[18];
			memcpy(mac_s, p, 17);
			mac_s[17] = '\0';
			uint8_t mac[6];
			if (md_parse_mac(mac_s, mac) == 0) {
				int dup = 0;
				for (int i = 0; i < count; i++) {
					if (memcmp(devs[i].mac, mac, 6) == 0) { dup = 1; break; }
				}
				if (!dup) {
					memcpy(devs[count].mac, mac, 6);
					size_t li = 0;
					if (eq < end && *eq == '=') {
						for (const char *q = eq + 1; q < end && li + 1 < PRESENCE_LABEL_LEN; q++) {
							char c = *q;
							if ((c >= '0' && c <= '9') ||
							    (c >= 'A' && c <= 'Z') ||
							    (c >= 'a' && c <= 'z') ||
							    c == ' ' || c == '-' || c == '_') {
								devs[count].label[li++] = c;
							}
						}
					}
					devs[count].label[li] = '\0';
					if (li == 0) {
						snprintf(devs[count].label, PRESENCE_LABEL_LEN, "Device %d", count + 1);
					}
					count++;
				}
			}
		}
		p = (*end == ',') ? (end + 1) : end;
	}
	return count;
}

/* Parse "http://host[:port][/path]" into host, port (default 80), and path (default "/").
 * Rejects non-http schemes, whitespace, control chars, quotes, and invalid ports. */
static inline int md_parse_http_url(const char *url,
                                    char *host, size_t host_sz,
                                    int *port,
                                    char *path, size_t path_sz)
{
	if (!url || !host || !port || !path || host_sz < 2 || path_sz < 2) return -1;
	if (strncmp(url, "http://", 7) != 0) return -1;

	/* Reject whitespace, control chars, and quotes anywhere in URL */
	for (const char *c = url; *c; c++) {
		unsigned char uc = (unsigned char)*c;
		if (uc <= 0x20 || uc >= 0x7f || uc == '"' || uc == '\'' || uc == '\\') {
			return -1;
		}
	}

	const char *p = url + 7;
	const char *slash = strchr(p, '/');
	const char *host_end = slash ? slash : (p + strlen(p));
	const char *colon = NULL;
	for (const char *c = p; c < host_end; c++) {
		if (*c == ':') { colon = c; break; }
	}

	size_t hlen = (size_t)((colon ? colon : host_end) - p);
	if (hlen == 0 || hlen >= host_sz) return -1;
	memcpy(host, p, hlen);
	host[hlen] = '\0';

	int pnum = 80;
	if (colon) {
		const char *pp = colon + 1;
		if (pp >= host_end) return -1;
		pnum = 0;
		for (const char *c = pp; c < host_end; c++) {
			if (*c < '0' || *c > '9') return -1;
			pnum = pnum * 10 + (*c - '0');
			if (pnum > 65535) return -1;
		}
		if (pnum < 1) return -1;
	}
	*port = pnum;

	if (slash) {
		size_t plen = strlen(slash);
		if (plen >= path_sz) return -1;
		memcpy(path, slash, plen + 1);
	} else {
		path[0] = '/';
		path[1] = '\0';
	}
	return 0;
}

/* Evaluate Smart Auto Day/Night target from ISP AE gain and hardware LDR.
 * Returns: 1 = Day, 0 = Night, -1 = hold current state (deadband / unavailable). */
static inline int md_eval_smart_ir_target(int is_night, int ldr, int ae_gain,
                                          int night_gain, int day_gain,
                                          int gain_exit_blocked)
{
	if (ae_gain < 0) {
		return (ldr == 1) ? 1 : ((ldr == 0) ? 0 : -1);
	}
	if (!is_night) {
		return (ae_gain >= night_gain) ? 0 : 1;
	}
	if (ldr == 1) {
		return 1;
	}
	if (!gain_exit_blocked && ae_gain <= day_gain) {
		return 1;
	}
	return 0;
}

#endif /* FANG_HWMON_MOTION_MATH_H */
