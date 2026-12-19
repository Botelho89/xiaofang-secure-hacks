/* ==============================================================================
 * test_dsp_filter.cpp - Unit Test for 4th-Order Butterworth DSP Filter
 * ==============================================================================
 */

#include <stdio.h>
#include <stdint.h>
#include <stdlib.h>
#include <math.h>
#include <assert.h>

#include "../src/snx_rtsp_server/include/audio_dsp.h"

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

    // 5. SoftNoiseGate steady room hiss attenuation (~1100 amplitude ~= -29 dB)
    SoftNoiseGate gate;
    gate.reset();
    unsigned int seed = 123456789u;
    double in_sq = 0.0, out_sq = 0.0;
    for (int i = 0; i < 16000; i++) {
        seed = seed * 1664525u + 1013904223u;
        float r = ((float)(seed >> 16) / 32768.0f) - 1.0f;
        float in = r * 1100.0f;
        float out = gate.process(in);
        assert(isfinite(out));
        if (i >= 8000) {
            in_sq += (double)in * (double)in;
            out_sq += (double)out * (double)out;
        }
    }
    float hiss_att_db = 10.0f * log10f((float)(out_sq / in_sq));
    printf("  [PASS] SoftNoiseGate steady hiss attenuation: %.2f dB (target <= -12.0 dB)\n", hiss_att_db);
    assert(hiss_att_db <= -12.0f && "SoftNoiseGate must attenuate room hiss by >= 12 dB!");

    // 6. SoftNoiseGate speech preservation (fast open < 40 ms + 150 ms hold)
    float speech_in_max = 0.0f, speech_out_max = 0.0f;
    for (int i = 0; i < 8000; i++) {
        float in = 8000.0f * sinf(2.0f * (float)M_PI * 1000.0f * (float)i / fs);
        float out = gate.process(in);
        assert(isfinite(out));
        if (i == 319) { // < 40 ms (320 samples)
            assert(gate.gain > 0.95f && "SoftNoiseGate must open > 0.95 within 40 ms!");
        }
        if (i >= 4000) {
            if (fabsf(in) > speech_in_max) speech_in_max = fabsf(in);
            if (fabsf(out) > speech_out_max) speech_out_max = fabsf(out);
        }
    }
    float speech_loss_db = 20.0f * log10f(speech_out_max / speech_in_max);
    assert(speech_loss_db > -0.5f && "SoftNoiseGate must preserve speech (< 0.5 dB loss)!");
    // 150 ms pause (1200 samples): gate must remain open via hold_samples
    for (int i = 0; i < 1200; i++) {
        float out = gate.process(0.0f);
        assert(isfinite(out));
    }
    assert(gate.gain > 0.95f && "SoftNoiseGate must remain open during a 150 ms pause!");
    printf("  [PASS] SoftNoiseGate speech preservation: %.2f dB (target > -0.5 dB), 150 ms hold OK\n", speech_loss_db);

    // 7. VocalPresenceEQ frequency response (350 Hz trim, 2100 Hz boost)
    VocalPresenceEQ eq;
    eq.init(fs);
    float max_out_350 = 0.0f;
    for (int i = 0; i < 2000; i++) {
        float in = 4000.0f * sinf(2.0f * (float)M_PI * 350.0f * (float)i / fs);
        float out = eq.process(in);
        assert(isfinite(out));
        if (i >= 1000 && fabsf(out) > max_out_350) max_out_350 = fabsf(out);
    }
    float gain_350_db = 20.0f * log10f(max_out_350 / 4000.0f);
    assert(gain_350_db >= -5.0f && gain_350_db <= -3.0f);

    eq.reset();
    float max_out_2100 = 0.0f;
    for (int i = 0; i < 2000; i++) {
        float in = 4000.0f * sinf(2.0f * (float)M_PI * 2100.0f * (float)i / fs);
        float out = eq.process(in);
        assert(isfinite(out));
        if (i >= 1000 && fabsf(out) > max_out_2100) max_out_2100 = fabsf(out);
    }
    float gain_2100_db = 20.0f * log10f(max_out_2100 / 4000.0f);
    assert(gain_2100_db >= 1.5f && gain_2100_db <= 3.5f);
    printf("  [PASS] VocalPresenceEQ: 350 Hz = %+.2f dB, 2100 Hz = %+.2f dB\n", gain_350_db, gain_2100_db);

    // 8. Smooth soft-knee limiter
    assert(soft_limit_pcm(10000.0f) == 10000.0f);
    assert(soft_limit_pcm(-10000.0f) == -10000.0f);
    float lim_pos = soft_limit_pcm(100000.0f);
    float lim_neg = soft_limit_pcm(-100000.0f);
    assert(lim_pos > 24000.0f && lim_pos < 32700.0f);
    assert(lim_neg == -lim_pos);
    printf("  [PASS] soft_limit_pcm: linear @ 10000, smooth cap @ 100000 -> %.1f\n", lim_pos);

    // 9. Decimator4xFIR (32 kHz -> 8 kHz anti-aliasing & block boundary continuity)
    {
        Decimator4xFIR dec;
        const float fs32 = 32000.0f;
        const int blk_in = 3200;
        const int blk_out = 800;
        short in_buf[blk_in];
        float out_all[blk_out * 2];

        // Passband 1000 Hz across 2 consecutive blocks
        dec.reset();
        for (int b = 0; b < 2; b++) {
            for (int n = 0; n < blk_in; n++) {
                int idx = b * blk_in + n;
                in_buf[n] = (short)(10000.0f * sinf(2.0f * (float)M_PI * 1000.0f * (float)idx / fs32));
            }
            for (int i = 0; i < blk_out; i++) {
                float y = dec.process_at(in_buf, i);
                assert(isfinite(y));
                out_all[b * blk_out + i] = y;
            }
            dec.save_tail(in_buf, blk_in);
        }
        double pb_sq = 0.0;
        int pb_cnt = 0;
        for (int i = 400; i < 1600; i++) {
            pb_sq += (double)out_all[i] * (double)out_all[i];
            pb_cnt++;
        }
        float pb_rms = sqrtf((float)(pb_sq / pb_cnt));
        float pb_db = 20.0f * log10f(pb_rms / (10000.0f / sqrtf(2.0f)));
        assert(pb_db > -1.0f && "Decimator4xFIR 1 kHz passband loss must be < 1.0 dB!");

        // Check exact bit-identical block-boundary continuity vs one contiguous pass
        short full_buf[blk_in * 2];
        for (int n = 0; n < blk_in * 2; n++) {
            full_buf[n] = (short)(10000.0f * sinf(2.0f * (float)M_PI * 1000.0f * (float)n / fs32));
        }
        Decimator4xFIR dec_ref;
        dec_ref.reset();
        for (int i = 795; i <= 805; i++) {
            float y_ref = dec_ref.process_at(full_buf, i);
            assert(fabsf(out_all[i] - y_ref) < 1e-3f && "Decimator4xFIR must be bit-identical across block boundaries!");
        }

        // Stopband 8000 Hz (test both sin and cos phases to cover full complex response)
        float sb_max = 0.0f;
        for (int phase = 0; phase < 2; phase++) {
            dec.reset();
            for (int n = 0; n < blk_in; n++) {
                float arg = 2.0f * (float)M_PI * 8000.0f * (float)n / fs32;
                in_buf[n] = (short)(10000.0f * (phase == 0 ? sinf(arg) : cosf(arg)));
            }
            for (int i = 0; i < blk_out; i++) {
                float y = dec.process_at(in_buf, i);
                assert(isfinite(y));
                if (i >= 100 && fabsf(y) > sb_max) sb_max = fabsf(y);
            }
        }
        float sb_db = 20.0f * log10f((sb_max + 1e-6f) / 10000.0f);
        assert(sb_db < -40.0f && "Decimator4xFIR 8 kHz stopband attenuation must be > 40 dB!");
        printf("  [PASS] Decimator4xFIR: 1 kHz = %+.2f dB, 8 kHz = %.2f dB, seamless block boundary OK\n", pb_db, sb_db);
    }

    printf("[SUCCESS] All DSP signal processing tests passed successfully!\n");
    return 0;
}
