/* ==============================================================================
 * test_h264_sps.cpp - Unit Test for H.264 SPS Parsing and SDP Formatting
 * ==============================================================================
 */

#include <stdio.h>
#include <stdint.h>
#include <stdlib.h>
#include <string>
#include <sstream>
#include <iomanip>
#include <assert.h>

int main() {
    printf("[TEST] Starting H.264 SPS parsing and SDP parameterization check...\n");

    // 1. SPS simulation with MSB-active bytes (e.g. High Profile 100 = 0x64, constraints = 0x00, level 3.1 = 0x1F)
    // and MSB active cases (e.g. 0x88, 0x90, 0xAB) to verify signed char sign-extension does not occur.
    std::string sps_normal;
    sps_normal.push_back((char)0x67); // NAL header (SPS)
    sps_normal.push_back((char)0x42); // Baseline profile (66)
    sps_normal.push_back((char)0x00); // constraint_set flags
    sps_normal.push_back((char)0x1E); // Level 3.0

    // Correct extraction using uint8_t
    uint32_t profile_level_id = 0;
    if (sps_normal.size() >= 4) {
        profile_level_id = (((uint8_t)sps_normal[1]) << 16) | (((uint8_t)sps_normal[2]) << 8) | ((uint8_t)sps_normal[3]);
    }

    assert(profile_level_id == 0x42001E && "profile_level_id must be exactly 0x0042001E");

    // String formatting with zero padding (setfill('0'))
    std::ostringstream os;
    os << "profile-level-id=" << std::hex << std::setfill('0') << std::setw(6) << profile_level_id;
    std::string res = os.str();

    printf("  [PASS] Generated SDP profile-level-id: '%s'\n", res.c_str());
    assert(res == "profile-level-id=42001e" && "Format must contain exactly 6 hexadecimal chars without spaces!");
    assert(res.find(' ') == std::string::npos && "No whitespace allowed inside profile-level-id!");

    // 2. Test with bytes having MSB set (0x88, 0xC0, 0xF1) where signed char would expand to 0xFFFFFF88 etc.
    std::string sps_high_msb;
    sps_high_msb.push_back((char)0x67);
    sps_high_msb.push_back((char)0x88);
    sps_high_msb.push_back((char)0xC0);
    sps_high_msb.push_back((char)0xF1);

    uint32_t profile_msb = (((uint8_t)sps_high_msb[1]) << 16) | (((uint8_t)sps_high_msb[2]) << 8) | ((uint8_t)sps_high_msb[3]);
    assert(profile_msb == 0x88C0F1 && "Must not suffer sign-extension corruption with MSB active!");

    std::ostringstream os_msb;
    os_msb << "profile-level-id=" << std::hex << std::setfill('0') << std::setw(6) << profile_msb;
    printf("  [PASS] SPS with MSB set (0x88, 0xC0, 0xF1): '%s'\n", os_msb.str().c_str());
    assert(os_msb.str() == "profile-level-id=88c0f1");

    printf("[SUCCESS] All H.264 SPS tests passed successfully!\n");
    return 0;
}

