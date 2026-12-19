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
 * - presence: +2.5 dB @ 2100 Hz (Q=0.85) lifts speech clarity without ringing
 *   now that 32 kHz oversampling opens the full 2.2-4.0 kHz consonant band.
 * =========================================================================== */
class VocalPresenceEQ {
private:
	AudioBiquad low_trim;
	AudioBiquad presence;

public:
	void init(float fs = 8000.0f) {
		low_trim.init_peaking(350.0f, fs, 0.8f, -4.0f);
		presence.init_peaking(2100.0f, fs, 0.85f, 2.5f);
	}

	void reset() {
		low_trim.reset();
		presence.reset();
	}

	inline float process(float sample) {
		return presence.process(low_trim.process(sample));
	}
};

/* ===========================================================================
 * DSP: Decimator4xFIR (13-tap symmetric Q15 integer anti-aliasing FIR)
 * Downsamples 32000 Hz -> 8000 Hz with Hann-windowed sinc (fc = 3000 Hz):
 *   1 kHz: -0.57 dB | 6 kHz: -29.1 dB | 8 kHz: -44.7 dB | 12 kHz: -62.8 dB
 * Integer-only MAC (zero soft-float calls inside FIR), max |acc| ~1.08e9
 * (safe inside signed 32-bit int).
 * =========================================================================== */
class Decimator4xFIR {
public:
	short hist[12];

	Decimator4xFIR() { reset(); }

	void reset() {
		for (int i = 0; i < 12; i++) hist[i] = 0;
	}

	inline int tap_sample(const short *buf, int base_idx) const {
		return (base_idx < 0) ? (int)hist[12 + base_idx] : (int)buf[base_idx];
	}

	inline float process_at(const short *buf, int out_idx) const {
		int end = 4 * out_idx; /* input indices [end - 12 .. end] */
		int x0, x1, x2, x3, x4, x5, x6, x7, x8, x9, x10, x11, x12;
		if (end >= 12) {
			const short *p = buf + (end - 12);
			x0  = p[0];  x1  = p[1];  x2  = p[2];  x3  = p[3];
			x4  = p[4];  x5  = p[5];  x6  = p[6];  x7  = p[7];
			x8  = p[8];  x9  = p[9];  x10 = p[10]; x11 = p[11]; x12 = p[12];
		} else {
			x0  = tap_sample(buf, end - 12); x1  = tap_sample(buf, end - 11);
			x2  = tap_sample(buf, end - 10); x3  = tap_sample(buf, end - 9);
			x4  = tap_sample(buf, end - 8);  x5  = tap_sample(buf, end - 7);
			x6  = tap_sample(buf, end - 6);  x7  = tap_sample(buf, end - 5);
			x8  = tap_sample(buf, end - 4);  x9  = tap_sample(buf, end - 3);
			x10 = tap_sample(buf, end - 2);  x11 = tap_sample(buf, end - 1);
			x12 = tap_sample(buf, end);
		}
		int acc = 6564 * x6
		        + 5884 * (x5 + x7)
		        + 4178 * (x4 + x8)
		        + 2227 * (x3 + x9)
		        +  766 * (x2 + x10)
		        +   82 * (x1 + x11)
		        -   35 * (x0 + x12);
		return (float)acc * (1.0f / 32768.0f);
	}

	inline void save_tail(const short *buf, int in_frames) {
		if (in_frames >= 12) {
			const short *tail = buf + (in_frames - 12);
			for (int i = 0; i < 12; i++) hist[i] = tail[i];
		} else {
			int keep = 12 - in_frames;
			for (int i = 0; i < keep; i++) hist[i] = hist[i + in_frames];
			for (int i = 0; i < in_frames; i++) hist[keep + i] = buf[i];
		}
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
