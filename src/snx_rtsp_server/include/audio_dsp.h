#ifndef AUDIO_DSP_H
#define AUDIO_DSP_H

#include <math.h>

/* ===========================================================================
 * DSP: Adaptive Soft Noise Gate / Downward Expander
 *
 * Optimized for ARM926EJ-S without FPU: 32-bit float only, zero logf/expf.
 * Attenuates steady electret mic hiss by ~-15 dB during silence while opening
 * quickly (~5 ms) on speech and holding for 250 ms to avoid word clipping.
 * =========================================================================== */
class SoftNoiseGate {
public:
	float sig_env;
	float noise_env;
	float gain;
	int   hold_samples;

	SoftNoiseGate() { reset(); }

	void reset() {
		sig_env      = 0.0f;
		noise_env    = 1200.0f;
		gain         = 0.18f; /* -15 dB floor */
		hold_samples = 0;
	}

	inline float process(float sample) {
		const float floor_gain = 0.18f;
		const float min_noise  = 120.0f;
		const float max_noise  = 3000.0f;
		const int   hold_max   = 2000; /* 250 ms @ 8 kHz */

		float a = fabsf(sample);

		/* Fast-attack / slow-release signal envelope */
		if (a > sig_env) {
			sig_env += 0.025f * (a - sig_env);
		} else {
			sig_env += 0.0015f * (a - sig_env);
		}

		/* Adaptive noise floor estimate tracking sig_env (same scale, never dragged up by speech) */
		if (sig_env < noise_env) {
			noise_env += 0.002f * (sig_env - noise_env);
		} else if (sig_env < noise_env * 1.8f) {
			noise_env += 0.0003f * (sig_env - noise_env);
		}
		if (noise_env < min_noise) noise_env = min_noise;
		else if (noise_env > max_noise) noise_env = max_noise;

		/* Hysteresis thresholds */
		float close_thr = noise_env * 1.35f;
		float open_thr  = noise_env * 1.9f;
		if (open_thr < 400.0f) open_thr = 400.0f;
		if (close_thr > open_thr - 50.0f) close_thr = open_thr - 50.0f;

		float target;
		if (sig_env >= open_thr) {
			hold_samples = hold_max;
			target = 1.0f;
		} else if (hold_samples > 0) {
			hold_samples--;
			target = 1.0f;
		} else if (sig_env <= close_thr) {
			target = floor_gain;
		} else {
			target = floor_gain + (1.0f - floor_gain) *
			         ((sig_env - close_thr) / (open_thr - close_thr));
		}

		/* Smooth gain slew (~5 ms attack, ~200 ms release) */
		if (target > gain) {
			gain += 0.025f * (target - gain);
		} else {
			gain += 0.0006f * (target - gain);
		}

		return sample * gain;
	}
};

/* ===========================================================================
 * DSP: General 2nd-Order Peaking Biquad (Direct Form II Transposed, 32-bit float)
 * =========================================================================== */
class AudioBiquad {
public:
	float b0, b1, b2;
	float a1, a2;
	float s1, s2;

	void init_peaking(float fc, float fs, float Q, float gain_db) {
		float A = powf(10.0f, gain_db / 40.0f);
		float w0 = 2.0f * (float)M_PI * fc / fs;
		float cos_w0 = cosf(w0);
		float alpha = sinf(w0) / (2.0f * Q);

		float a0 = 1.0f + alpha / A;
		b0 = (1.0f + alpha * A) / a0;
		b1 = (-2.0f * cos_w0) / a0;
		b2 = (1.0f - alpha * A) / a0;
		a1 = (-2.0f * cos_w0) / a0;
		a2 = (1.0f - alpha / A) / a0;
		reset();
	}

	void reset() {
		s1 = 0.0f;
		s2 = 0.0f;
	}

	inline float process(float in) {
		float out = b0 * in + s1;
		s1 = b1 * in - a1 * out + s2;
		s2 = b2 * in - a2 * out;
		return out;
	}
};

/* ===========================================================================
 * DSP: VocalPresenceEQ (calibrated from live TV spectrum on XiaoFang 1S)
 * - low_trim: -4.0 dB @ 350 Hz (Q=0.8) tames boomy 200-500 Hz enclosure peak
 * - presence: +9.0 dB @ 2100 Hz (Q=0.85) lifts 1.2-3.2 kHz speech clarity
 * =========================================================================== */
class VocalPresenceEQ {
private:
	AudioBiquad low_trim;
	AudioBiquad presence;

public:
	void init(float fs = 8000.0f) {
		low_trim.init_peaking(350.0f, fs, 0.8f, -4.0f);
		presence.init_peaking(2100.0f, fs, 0.85f, 9.0f);
	}

	void reset() {
		low_trim.reset();
		presence.reset();
	}

	inline float process(float sample) {
		return presence.process(low_trim.process(sample));
	}
};

/* Smooth soft-knee limiter (linear <= 24000, asymptotically caps < 32700). */
static inline float soft_limit_pcm(float x) {
	const float knee = 24000.0f;
	const float headroom = 8000.0f;
	const float cap = 32700.0f;

	float ax = fabsf(x);
	if (ax <= knee) return x;

	float over = ax - knee;
	float y = knee + headroom * (over / (over + headroom));
	if (y > cap) y = cap;
	return (x < 0.0f) ? -y : y;
}

#endif /* AUDIO_DSP_H */
