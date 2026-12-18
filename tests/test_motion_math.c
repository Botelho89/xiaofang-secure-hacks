#include <assert.h>
#include <stdio.h>
#include <stdint.h>

#include "../src/fang_hwmon/motion_math.h"

static void test_sensitivity_mapping(void)
{
	assert(md_sensitivity_to_threshold(1) == 0xa0);
	assert(md_sensitivity_to_threshold(0) == 0xa0);
	assert(md_sensitivity_to_threshold(-10) == 0xa0);
	assert(md_sensitivity_to_threshold(100) == 0x10);
	assert(md_sensitivity_to_threshold(150) == 0x10);

	/* Monotonically non-increasing as sensitivity increases */
	int prev = md_sensitivity_to_threshold(1);
	for (int s = 2; s <= 100; s++) {
		int cur = md_sensitivity_to_threshold(s);
		assert(cur <= prev);
		assert(cur >= MD_THRESH_MIN && cur <= MD_THRESH_MAX);
		prev = cur;
	}
	printf("[PASS] test_sensitivity_mapping\n");
}

static void test_parse_and_popcount(void)
{
	uint32_t rep[MD_WORDS];
	uint32_t mask[MD_WORDS] = {0, 0, 0, 0, 0, 0};

	assert(md_parse_words("0x4000f000 0x80002000 0x6000c000 0xc000 0x0 0x4000000", rep) == 0);
	assert(rep[0] == 0x4000f000u);
	assert(rep[4] == 0x0u);
	assert(rep[5] == 0x04000000u);

	/* 5 + 2 + 4 + 2 + 0 + 1 = 14 active blocks */
	assert(md_popcount_reports(rep, mask) == 14);

	/* Masking out word 0 removes its 5 bits -> 9 remaining */
	mask[0] = 0xffffffffu;
	assert(md_popcount_reports(rep, mask) == 9);

	/* Masking out everything -> 0 */
	for (int i = 0; i < MD_WORDS; i++) mask[i] = 0xffffffffu;
	assert(md_popcount_reports(rep, mask) == 0);

	/* Invalid input fails cleanly and zeroes output */
	assert(md_parse_words("0x1 0x2", rep) == -1);
	assert(rep[0] == 0 && rep[1] == 0);
	printf("[PASS] test_parse_and_popcount\n");
}

static void test_snap_name_validation(void)
{
	assert(md_is_valid_snap_name("20261216_193501_b04.jpg") == 1);
	assert(md_is_valid_snap_name("20261216_193501_b192.jpg") == 1);
	assert(md_is_valid_snap_name("20261216_193501_b5.jpg") == 1);
	/* Reject traversal, wrong ext, malformed */
	assert(md_is_valid_snap_name("../etc/passwd") == 0);
	assert(md_is_valid_snap_name("20261216_193501_b04.png") == 0);
	assert(md_is_valid_snap_name("20261216_193501_b04.jpg.tmp") == 0);
	assert(md_is_valid_snap_name("20261216_193501_b1234.jpg") == 0);
	assert(md_is_valid_snap_name("") == 0);
	assert(md_is_valid_snap_name(NULL) == 0);
	printf("[PASS] test_snap_name_validation\n");
}

static void test_mac_and_devices(void)
{
	uint8_t mac[6];
	char fmt[18];
	assert(md_parse_mac("F4:B5:20:08:41:72", mac) == 0);
	md_format_mac(mac, fmt);
	assert(strcmp(fmt, "f4:b5:20:08:41:72") == 0);

	assert(md_parse_mac("00:00:00:00:00:00", mac) == -1);
	assert(md_parse_mac("ff:ff:ff:ff:ff:ff", mac) == -1);
	assert(md_parse_mac("zz:bb:cc:dd:ee:ff", mac) == -1);
	assert(md_parse_mac("11:22:33", mac) == -1);

	struct presence_dev_cfg devs[PRESENCE_MAX_DEVS];
	int n = md_parse_devices(
		"F4:B5:20:08:41:72=William,11:22:33:44:55:66=Namorada,f4:b5:20:08:41:72=Dup,bad=Skip,aa:bb:cc:dd:ee:01=",
		devs, PRESENCE_MAX_DEVS);
	assert(n == 3);
	assert(strcmp(devs[0].label, "William") == 0);
	assert(strcmp(devs[1].label, "Namorada") == 0);
	assert(strcmp(devs[2].label, "Device 3") == 0);
	printf("[PASS] test_mac_and_devices\n");
}

static void test_http_url_parser(void)
{
	char host[128], path[192];
	int port = 0;

	assert(md_parse_http_url("http://192.168.10.50:8123/api/webhook/xiaofang",
	                         host, sizeof(host), &port, path, sizeof(path)) == 0);
	assert(strcmp(host, "192.168.10.50") == 0);
	assert(port == 8123);
	assert(strcmp(path, "/api/webhook/xiaofang") == 0);

	assert(md_parse_http_url("http://homeassistant.local",
	                         host, sizeof(host), &port, path, sizeof(path)) == 0);
	assert(strcmp(host, "homeassistant.local") == 0);
	assert(port == 80);
	assert(strcmp(path, "/") == 0);

	/* Reject https, missing host, bad port, whitespace/injection */
	assert(md_parse_http_url("https://example.com/hook", host, sizeof(host), &port, path, sizeof(path)) == -1);
	assert(md_parse_http_url("http://:8123/x", host, sizeof(host), &port, path, sizeof(path)) == -1);
	assert(md_parse_http_url("http://192.168.10.50:99999/x", host, sizeof(host), &port, path, sizeof(path)) == -1);
	assert(md_parse_http_url("http://192.168.10.50/a b", host, sizeof(host), &port, path, sizeof(path)) == -1);
	assert(md_parse_http_url("http://192.168.10.50/a\r\nX:1", host, sizeof(host), &port, path, sizeof(path)) == -1);
	printf("[PASS] test_http_url_parser\n");
}

static void test_cluster_and_flash(void)
{
	uint32_t rep[MD_WORDS] = {0, 0, 0, 0, 0, 0};
	uint32_t mask[MD_WORDS] = {0, 0, 0, 0, 0, 0};

	/* 4 scattered isolated blocks -> popcount=4, largest_cluster=1 */
	rep[0] = (1u << 0) | (1u << 5);   /* row 0 cols 0, 5 */
	rep[1] = (1u << 10);              /* row 2 col 10 */
	rep[3] = (1u << 20);              /* row 7 col 4 */
	assert(md_popcount_reports(rep, mask) == 4);
	assert(md_largest_cluster(rep, mask) == 1);

	/* 2x2 contiguous block at row 0..1, cols 2..3 -> cluster=4 */
	memset(rep, 0, sizeof(rep));
	rep[0] = (1u << 2) | (1u << 3) | (1u << 18) | (1u << 19);
	assert(md_popcount_reports(rep, mask) == 4);
	assert(md_largest_cluster(rep, mask) == 4);

	/* Masking out one corner splits/shrinks cluster to 3 */
	mask[0] = (1u << 2);
	assert(md_largest_cluster(rep, mask) == 3);
	assert(md_monitored_blocks(mask) == 191);

	/* Real room flash case: 63 of 68 monitored blocks -> 92% >= 75% => flash */
	assert(md_is_global_flash(63, 68, 75) == 1);
	assert(md_is_global_flash(20, 68, 75) == 0);
	assert(md_is_global_flash(63, 68, 0) == 0); /* disabled */
	assert(md_is_global_flash(6, 6, 75) == 0);  /* tiny zone (<8) never flash-rejected */
	printf("[PASS] test_cluster_and_flash\n");
}

static void test_smart_ir_eval(void)
{
	const int NG = IR_NIGHT_GAIN_DEF; /* 4500 */
	const int DG = IR_DAY_GAIN_DEF;   /* 3400 */

	/* Room light ON (ldr=0, gain=2896): stays Day, exits Night unless blocked */
	assert(md_eval_smart_ir_target(0, 0, 2896, NG, DG, 0) == 1);
	assert(md_eval_smart_ir_target(1, 0, 2896, NG, DG, 0) == 1);
	assert(md_eval_smart_ir_target(1, 0, 2896, NG, DG, 1) == 0);

	/* Room light OFF (ldr=0, gain=6144): enters Night, stays Night */
	assert(md_eval_smart_ir_target(0, 0, 6144, NG, DG, 0) == 0);
	assert(md_eval_smart_ir_target(1, 0, 6144, NG, DG, 0) == 0);

	/* Hysteresis deadband (ldr=0, gain=4000): holds current state */
	assert(md_eval_smart_ir_target(0, 0, 4000, NG, DG, 0) == 1);
	assert(md_eval_smart_ir_target(1, 0, 4000, NG, DG, 0) == 0);

	/* Strong daylight (ldr=1) always exits Night even if gain-exit is locked */
	assert(md_eval_smart_ir_target(1, 1, 5000, NG, DG, 1) == 1);

	/* Fallback when AE gain is unavailable (< 0) */
	assert(md_eval_smart_ir_target(0, 1, -1, NG, DG, 0) == 1);
	assert(md_eval_smart_ir_target(0, 0, -1, NG, DG, 0) == 0);
	assert(md_eval_smart_ir_target(0, -1, -1, NG, DG, 0) == -1);
	printf("[PASS] test_smart_ir_eval\n");
}

int main(void)
{
	test_sensitivity_mapping();
	test_parse_and_popcount();
	test_snap_name_validation();
	test_mac_and_devices();
	test_http_url_parser();
	test_cluster_and_flash();
	test_smart_ir_eval();
	printf("All motion_math tests passed!\n");
	return 0;
}
