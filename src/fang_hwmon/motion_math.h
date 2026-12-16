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

#endif /* FANG_HWMON_MOTION_MATH_H */
