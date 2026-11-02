/* ==============================================================================
 * test_dsp_filter.cpp - Unit Test for 4th-Order Butterworth DSP Filter
 * ==============================================================================
 */

#include <stdio.h>
#include <stdint.h>
#include <stdlib.h>
#include <math.h>
#include <assert.h>

class AudioBiquadHPF {
public:
	float b0;
	float a1, a2;
	float s1, s2;

	void init(float fc, float fs, float Q) {
		float w0 = 2.0f * (float)M_PI * fc / fs;
		float cos_w0 = cosf(w0);
		float alpha = sinf(w0) / (2.0f * Q);

		float a0 = 1.0f + alpha;
		b0 = ((1.0f + cos_w0) * 0.5f) / a0;
		a1 = (-2.0f * cos_w0) / a0;
		a2 = (1.0f - alpha) / a0;

		reset();
	}

	void reset() {
		s1 = 0.0f;
		s2 = 0.0f;
	}

	inline float process(float in) {
		float out = b0 * in + s1;
		s1 = (-2.0f * b0) * in - a1 * out + s2;
		s2 = b0 * in - a2 * out;
		return out;
	}
};

class SpeechEnhancerHPF {
private:
	AudioBiquadHPF stage1;
	AudioBiquadHPF stage2;

public:
	void init(float fc = 220.0f, float fs = 8000.0f) {
		stage1.init(fc, fs, 0.54119610f);
		stage2.init(fc, fs, 1.30656296f);
	}

	void reset() {
		stage1.reset();
		stage2.reset();
	}

	inline float process(float sample) {
		return stage2.process(stage1.process(sample));
	}
};

int main() {
    printf("[TEST] Running 4th-order Butterworth DSP acoustic filter validation...\n");

    SpeechEnhancerHPF hpf;
    hpf.init(220.0f, 8000.0f);

    const float fs = 8000.0f;

    // 1. Power mains hum attenuation test (60 Hz)
    float max_out_60 = 0.0f;
    for (int i = 0; i < 2000; i++) {
        float in = 10000.0f * sinf(2.0f * (float)M_PI * 60.0f * (float)i / fs);
        float out = hpf.process(in);
        if (i >= 1000) { // Wait for transient settling
            if (fabsf(out) > max_out_60) max_out_60 = fabsf(out);
        }
    }
    float att_60_db = 20.0f * log10f(max_out_60 / 10000.0f);
    printf("  [PASS] 60 Hz hum attenuation: %.2f dB (target < -40.0 dB)\n", att_60_db);
    assert(att_60_db < -40.0f && "60 Hz attenuation must exceed 40 dB!");

    // 2. Vocal passband preservation test (1000 Hz)
    hpf.reset();
    float max_out_1000 = 0.0f;
    for (int i = 0; i < 2000; i++) {
        float in = 10000.0f * sinf(2.0f * (float)M_PI * 1000.0f * (float)i / fs);
        float out = hpf.process(in);
        if (i >= 1000) {
            if (fabsf(out) > max_out_1000) max_out_1000 = fabsf(out);
        }
    }
    float att_1000_db = 20.0f * log10f(max_out_1000 / 10000.0f);
    printf("  [PASS] 1000 Hz vocal preservation: %.2f dB (target > -1.0 dB)\n", att_1000_db);
    assert(att_1000_db > -1.0f && "1000 Hz attenuation must be minimal (< 1.0 dB insertion loss)!");

    // 3. DC bias rejection test
    hpf.reset();
    float dc_in = 8000.0f; // Typical Sigma-Delta ADC DC offset
    float last_out = 0.0f;
    for (int i = 0; i < 1000; i++) {
        last_out = hpf.process(dc_in);
    }
    printf("  [PASS] DC Rejection: Input = %.1f, Output after 125ms = %.4f (expected ~ 0)\n", dc_in, last_out);
    assert(fabsf(last_out) < 1.0f && "DC bias must be completely eliminated by HPF!");

    // 4. Numerical stability and divergence test (NaN/Inf)
    hpf.reset();
    for (int i = 0; i < 100000; i++) {
        float in = (float)((rand() % 65536) - 32768);
        float out = hpf.process(in);
        assert(!isnan(out) && !isinf(out) && "Filter output must not diverge to NaN or Infinity!");
    }
    printf("  [PASS] Numerical stability verified over 100,000 randomized noisy samples\n");

    printf("[SUCCESS] All DSP signal processing tests passed successfully!\n");
    return 0;
}
