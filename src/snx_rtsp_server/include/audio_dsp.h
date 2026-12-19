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
		const float max_noise  = 2200.0f;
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

#endif /* AUDIO_DSP_H */
