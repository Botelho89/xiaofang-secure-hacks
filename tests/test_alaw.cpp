/* ==============================================================================
 * test_alaw.cpp - Unit Test for ITU-T G.711 A-law Encoding
 * ==============================================================================
 */

#include <stdio.h>
#include <stdint.h>
#include <stdlib.h>
#include <assert.h>

// Official ITU-T G.711 reference implementation
static inline uint8_t itut_g711_alaw_ref(int16_t pcm_val) {
    int mask;
    int seg;
    uint8_t aval;

    pcm_val = pcm_val >> 3;

    if (pcm_val >= 0) {
        mask = 0xD5;
    } else {
        mask = 0x55;
        pcm_val = -pcm_val - 1;
    }

    if (pcm_val < 32) seg = 0;
    else if (pcm_val < 64) seg = 1;
    else if (pcm_val < 128) seg = 2;
    else if (pcm_val < 256) seg = 3;
    else if (pcm_val < 512) seg = 4;
    else if (pcm_val < 1024) seg = 5;
    else if (pcm_val < 2048) seg = 6;
    else if (pcm_val < 4096) seg = 7;
    else seg = 8;

    if (seg >= 8) {
        return (uint8_t)(0x7F ^ mask);
    } else {
        aval = (uint8_t)(seg << 4);
        if (seg < 2)
            aval |= (pcm_val >> 1) & 0x0F;
        else
            aval |= (pcm_val >> seg) & 0x0F;
        return (uint8_t)(aval ^ mask);
    }
}

// Implementation under test (from sn98600_record_audio.cpp)
static inline uint8_t pcm_to_alaw(int16_t pcm_val) {
    int mask;
    uint8_t aval;

    if (pcm_val >= 0) {
        mask = 0xD5;
    } else {
        mask = 0x55;
        pcm_val = -pcm_val - 1;
        if (pcm_val < 0) pcm_val = 32767;
    }

    int val = pcm_val >> 3;

    if (val < 32) {
        aval = (uint8_t)((val >> 1) & 0x0F);
    } else if (val < 64) {
        aval = (uint8_t)((1 << 4) | ((val >> 1) & 0x0F));
    } else if (val < 128) {
        aval = (uint8_t)((2 << 4) | ((val >> 2) & 0x0F));
    } else if (val < 256) {
        aval = (uint8_t)((3 << 4) | ((val >> 3) & 0x0F));
    } else if (val < 512) {
        aval = (uint8_t)((4 << 4) | ((val >> 4) & 0x0F));
    } else if (val < 1024) {
        aval = (uint8_t)((5 << 4) | ((val >> 5) & 0x0F));
    } else if (val < 2048) {
        aval = (uint8_t)((6 << 4) | ((val >> 6) & 0x0F));
    } else {
        aval = (uint8_t)((7 << 4) | ((val >> 7) & 0x0F));
    }

    return (uint8_t)(aval ^ mask);
}

int main() {
    printf("[TEST] Running ITU-T G.711 A-law encoding validation...\n");

    // 1. Validate silence code word (0x0000 -> 0xD5)
    uint8_t zero_code = pcm_to_alaw(0);
    assert(zero_code == 0xD5 && "PCM silence (0) must strictly map to code 0xD5!");
    printf("  [PASS] PCM Silence 0 -> Code 0xD5\n");

    // 2. Exhaustive test across entire int16_t domain (-32768 to 32767)
    int mismatches = 0;
    for (int i = -32768; i <= 32767; i++) {
        uint8_t expected = itut_g711_alaw_ref((int16_t)i);
        uint8_t actual = pcm_to_alaw((int16_t)i);
        if (expected != actual) {
            mismatches++;
            if (mismatches <= 5) {
                printf("  [FAIL] Mismatch at PCM %d: expected 0x%02X, got 0x%02X\n",
                       i, expected, actual);
            }
        }
    }

    assert(mismatches == 0 && "Total ITU-T mismatches must be zero!");
    printf("  [PASS] All 65536 inputs match ITU-T reference 100%%\n");

    // 3. Monotonic boundary test between chord 0 and chord 1
    uint8_t c31 = pcm_to_alaw(248);
    uint8_t c32 = pcm_to_alaw(256);
    uint8_t raw31 = c31 ^ 0xD5;
    uint8_t raw32 = c32 ^ 0xD5;
    assert(raw31 == 0x0F && "Chord 0 upper bound must be quantization step 15 (0x0F)");
    assert(raw32 == 0x10 && "Chord 1 lower bound must be chord 1 step 0 (0x10)");
    printf("  [PASS] Monotonic continuity across seg0 -> seg1 boundary (0x%02X -> 0x%02X)\n", raw31, raw32);

    printf("[SUCCESS] All ITU-T G.711 A-law tests passed successfully!\n");
    return 0;
}
