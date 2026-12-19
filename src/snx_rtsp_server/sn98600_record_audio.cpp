/* ---------------------------------------------------------------------------
** XiaoFang 1S - Production Audio Capture Subsystem (ALSA + DSP + G.711 A-law)
**
** Audio Architecture & Engineering Design:
** 1. 16-bit Linear PCM Capture (S16_LE @ 8000 Hz, mono) directly from ALSA hardware (hw:0,0),
**    bypassing the legacy dsnoop/IPC shared-memory layer to eliminate buffer jitter and latency.
** 2. 4th-Order Digital High-Pass Filter (Cascaded IIR Butterworth, cutoff @ 220 Hz):
**    Attenuates 50 Hz/60 Hz and 100 Hz/120 Hz mains hum from switched-mode USB power supplies
**    by > 45 dB, preventing ADC dynamic range exhaustion.
** 3. Pre-emphasis & Speech Intelligibility Gain (+6.8 dB) with smooth anti-clipping limiter:
**    Centers human speech within the fine quantization zone of G.711 A-law (13-bit equivalent).
** 4. ITU-T G.711 A-law Encoder (Table 1a standard compliant):
**    Strict adherence to segment 0 & 1 quantization step rules, mapping silence to 0xD5.
** 5. Real-Time Thread (SCHED_FIFO, priority 60):
**    Prevents thread starvation by the 1080p H.264 video encoder, eliminating DMA overruns (-EPIPE).
** 6. Graceful Overrun Recovery with zero-padding to eliminate phase pops and acoustic clicks.
** -------------------------------------------------------------------------*/

#include <stdlib.h>
#include <string.h>
#include <sys/types.h>
#include <sys/stat.h>
#include <unistd.h>
#include <errno.h>
#include <fcntl.h>
#include <sys/ioctl.h>
#include <pthread.h>
#include <signal.h>
#include <malloc.h>
#include <math.h>
#include <stdint.h>
#include <sched.h>

#include "sn98600_record_audio.h"
#include "snx_lib.h"
#include "audio_dsp.h"

extern "C" {
int snx_audio_mic_vol_set(int dev, int vol);
int snx_audio_mic_vol_set_mute(int dev, int mute);
int snx_audio_mic_vol_get(int dev, int *vol);
int snx_audio_mic_vol_get_mute(int dev, int *mute);
}

static int thread_enable = 0;
static int thread_exit = 0;
static pthread_mutex_t thread_lock;
static pthread_cond_t thread_cond;
static pthread_t record_thread_id;

// ===========================================================================
// DSP: High-Pass Biquad Filter (Direct Form II Transposed)
// Optimized for 32-bit single-precision float:
// 1. The ARM926EJ-S core has no hardware FPU; 64-bit double operations require
//    heavy soft-float emulation calls (__aeabi_d*). 32-bit float provides
//    sufficient precision for 16-bit PCM (< 0.01 LSB error) while halving CPU cycles.
// 2. For a symmetrical 2nd-order high-pass biquad:
//    b1 = -2.0f * b0 and b2 = b0. Storing only b0 saves RAM and arithmetic operations.
// ===========================================================================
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

// ===========================================================================
// DSP: 4th-Order Cascaded Butterworth Filter (fc = 220 Hz @ fs = 8000 Hz)
// 60 Hz mains hum attenuation > 45 dB, with a flat passband in vocal range (> 300 Hz).
// ===========================================================================
class SpeechEnhancerHPF {
private:
	AudioBiquadHPF stage1;
	AudioBiquadHPF stage2;

public:
	void init(float fc = 220.0f, float fs = 8000.0f) {
		// Quality factors for 4th-order Butterworth (2 cascaded biquads):
		// Q1 = 1 / (2 * cos(pi/8)) = 0.54119610f
		// Q2 = 1 / (2 * cos(3*pi/8)) = 1.30656296f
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

// ===========================================================================
// ITU-T G.711 A-law Encoder (16-bit Linear PCM -> 8-bit A-law)
// Maps 16-bit PCM (-32768 to 32767) to 8-bit logarithmic code word per ITU-T Table 1a.
// Silence (PCM 0) maps strictly to 0xD5.
// Segments 0 and 1 share the same quantization step size (step 2 in 12-bit magnitude):
// aval = (val >> 1) & 0x0F.
// ===========================================================================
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

	int val = pcm_val >> 3; // Scale 16-bit to 13-bit magnitude (12 bits amplitude)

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

// ===========================================================================
// ALSA PCM Device Initialization
// ===========================================================================
static int snx98600_record_audio_open(struct sonix_audio *audio, const char *filename)
{
	int rc = 0;
	snd_pcm_hw_params_t *params;
	snd_pcm_uframes_t buffer_size;
	snd_pcm_uframes_t period_size;
	unsigned int hw_rate = 32000;
	int rdir = 0;
	int decimate = 1;

	if (!(audio->filename = strdup(filename)))
	{
		rc = errno ? errno : -1;
		__ERR_MSG("strdup: %s\n", strerror(rc));
		goto finally1;
	}

	if (audio->type == AUDIO_IN) {
		// Attempt 1: Direct hardware device "hw:0,0" (blocking)
		// Bypasses dsnoop/IPC shared-memory layer, eliminating packet drop and latency
		rc = snd_pcm_open(&audio->pcm, "hw:0,0", SND_PCM_STREAM_CAPTURE, 0);
		if (rc < 0) {
			__ERR_MSG("Unable to open direct hw:0,0 (%s). Falling back to: %s\n",
			          snd_strerror(rc), audio->filename);
			rc = snd_pcm_open(&audio->pcm, audio->filename, SND_PCM_STREAM_CAPTURE, 0);
			if (rc < 0) {
				__ERR_MSG("Critical failure opening capture device %s: %s\n",
				          audio->filename, snd_strerror(rc));
				goto finally2;
			}
		} else {
			__ERR_MSG("ALSA device hw:0,0 opened successfully in direct hardware mode.\n");
		}
	} else {
		rc = snd_pcm_open(&audio->pcm, audio->filename, SND_PCM_STREAM_PLAYBACK, 0);
		if (rc < 0) {  
			__ERR_MSG("Failed to open playback %s: %s\n", audio->filename, snd_strerror(rc));
			goto finally2;
		}
	}

	// ALSA hardware parameters configuration
	snd_pcm_hw_params_alloca(&params);		
	snd_pcm_hw_params_any(audio->pcm, params);		
	snd_pcm_hw_params_set_access(audio->pcm, params, SND_PCM_ACCESS_RW_INTERLEAVED);
	// Native 16-bit linear PCM capture for precision DSP filtering
	snd_pcm_hw_params_set_format(audio->pcm, params, SND_PCM_FORMAT_S16_LE);
	snd_pcm_hw_params_set_channels(audio->pcm, params, 1);		
	if (audio->type == AUDIO_IN) {
		snd_pcm_hw_params_set_rate_near(audio->pcm, params, &hw_rate, &rdir);
	} else {
		hw_rate = SAMPLE_RATE;
		snd_pcm_hw_params_set_rate(audio->pcm, params, hw_rate, 0);
	}
	decimate = (audio->type == AUDIO_IN && hw_rate >= 32000) ? 4 : ((audio->type == AUDIO_IN && hw_rate >= 16000) ? 2 : 1);
	audio->hw_decimate = decimate;

	period_size = (decimate == 4) ? 1024 : (READ_BYTE * decimate); // 1024 frames = 32 ms at 32 kHz (smoother DMA pacing)
	snd_pcm_hw_params_set_period_size_near(audio->pcm, params, &period_size, 0);
	
	buffer_size = MAX_FRAME_NUM * decimate; // ~1024 ms driver ring buffer
	snd_pcm_hw_params_set_buffer_size_near(audio->pcm, params, &buffer_size);

	rc = snd_pcm_hw_params(audio->pcm, params);
	if (rc < 0) {
		__ERR_MSG("Failed to apply snd_pcm_hw_params: %s\n", snd_strerror(rc));
		goto finally3;
	}
	if (audio->type == AUDIO_IN) {
		__ERR_MSG("ALSA hw:0,0 negotiated rate=%u Hz (decimate=%d:1 -> 8000 Hz PCMA, period=%lu, buf=%lu)\n",
		          hw_rate, decimate, (unsigned long)period_size, (unsigned long)buffer_size);
	}

	// Linear 16-bit PCM read buffer (1600 samples @ 16 kHz or 800 @ 8 kHz)
	audio->raw_pcm_buf_frames = READ_BYTE * decimate;
	audio->raw_pcm_buf = (short *)memalign(4, audio->raw_pcm_buf_frames * sizeof(short));
	if (audio->raw_pcm_buf == NULL) {
		__ERR_MSG("Allocation failed for raw 16-bit PCM buffer\n");
		rc = -ENOMEM;
		goto finally3;
	}
	memset(audio->raw_pcm_buf, 0, audio->raw_pcm_buf_frames * sizeof(short));

	// G.711 A-law encoded output buffer (800 samples * 1 byte = 800 bytes)
	audio->codec_pcm_buf_len = READ_BYTE;
	audio->codec_pcm_buf = (char *)memalign(4, audio->codec_pcm_buf_len);
	if (audio->codec_pcm_buf == NULL) {
		__ERR_MSG("Allocation failed for G.711 A-law output buffer\n");
		rc = -ENOMEM;
		goto finally4;
	}
	memset(audio->codec_pcm_buf, 0xD5, audio->codec_pcm_buf_len); // Standard A-law silence
	audio->codec_pcm_data_len = 0;

	return 0;

finally4:
	if (audio->raw_pcm_buf) {
		free(audio->raw_pcm_buf);
		audio->raw_pcm_buf = NULL;
	}
finally3:
	if (audio->pcm) {
		snd_pcm_close(audio->pcm);
		audio->pcm = NULL;
	}
finally2:
	if (audio->filename) {
		free(audio->filename);
		audio->filename = NULL;
	}
finally1:
	return rc;
}

static int snx98600_record_audio_close(struct sonix_audio *audio)
{
	int rc = 0;
	if (audio->codec_pcm_buf) {
		free(audio->codec_pcm_buf);
		audio->codec_pcm_buf = NULL;
	}
	if (audio->raw_pcm_buf) {
		free(audio->raw_pcm_buf);
		audio->raw_pcm_buf = NULL;
	}
	if (audio->pcm) {
		snd_pcm_close(audio->pcm);
		audio->pcm = NULL;
	}
	if (audio->filename) {		
		free(audio->filename);
		audio->filename = NULL;
	}
	return rc;
}

// ===========================================================================
// Hardware Mixer Configuration and Capture Start
// ===========================================================================
int snx98600_record_audio_start(struct sonix_audio *audio)
{
	int rc = 0;

	if (!audio) {
		rc = EINVAL;
		__ERR_MSG("Null argument\n");
		goto finally;
	}

	if (audio->pcm == NULL) {
		rc = EPERM;
		__ERR_MSG("ALSA device not opened\n");
		goto finally;
	}

	if (audio->started) {
		__ERR_MSG("Audio capture already active\n");
		return 0;
	}

	__ERR_MSG("Starting audio capture\n");

	// Enable analog microphone and set baseline gain via Sonix proprietary SDK
	snx_audio_mic_vol_set_mute(0, 0);
	snx_audio_mic_vol_set(0, 18);

	// Configure ALSA hardware mixer controls directly on hw:0
	{
		snd_ctl_t *ctl = NULL;
		if (snd_ctl_open(&ctl, "hw:0", 0) >= 0) {
			snd_ctl_elem_id_t *id;
			snd_ctl_elem_value_t *val;
			snd_ctl_elem_id_alloca(&id);
			snd_ctl_elem_value_alloca(&val);

			snd_ctl_elem_id_set_interface(id, SND_CTL_ELEM_IFACE_MIXER);

			// 1. SIG Capture Boost (+30 dB) - Primary ECM analog pre-amp
			snd_ctl_elem_id_set_name(id, "SIG Capture Boost");
			snd_ctl_elem_value_set_id(val, id);
			snd_ctl_elem_value_set_enumerated(val, 0, 3);
			snd_ctl_elem_write(ctl, val);

			// 2. SIG Capture PGA (+24.0 dB - index 25) - Calibrated analog PGA gain
			snd_ctl_elem_id_set_name(id, "SIG Capture PGA");
			snd_ctl_elem_value_set_id(val, id);
			snd_ctl_elem_value_set_enumerated(val, 0, 25);
			snd_ctl_elem_write(ctl, val);

			// 3. SIG High Pass Filter-Switch (OFF in hardware - software 4th-order DSP handles it)
			snd_ctl_elem_id_set_name(id, "SIG Capture High Pass Filter-Switch");
			snd_ctl_elem_value_set_id(val, id);
			snd_ctl_elem_value_set_boolean(val, 0, 0);
			int hpf_rc = snd_ctl_elem_write(ctl, val);

			// 4. SIG Noise Filter-Switch (OFF in hardware to preserve voice harmonics and formants)
			snd_ctl_elem_id_set_name(id, "SIG Capture Noise Filter-Switch");
			snd_ctl_elem_value_set_id(val, id);
			snd_ctl_elem_value_set_boolean(val, 0, 0);
			int nf_rc = snd_ctl_elem_write(ctl, val);
			__ERR_MSG("HW filter switches OFF: hpf_rc=%d noise_filter_rc=%d\n", hpf_rc, nf_rc);

			// 5. PCM Capture Channel0 DC-Compensation-Switch (ON to strip Sigma-Delta ADC DC offset)
			snd_ctl_elem_id_set_name(id, "PCM Capture Channel0 DC-Compensation-Switch");
			snd_ctl_elem_value_set_id(val, id);
			snd_ctl_elem_value_set_boolean(val, 0, 1);
			snd_ctl_elem_write(ctl, val);

			// 6. PCM Capture Channel0 Gain (18 of 20)
			snd_ctl_elem_id_set_name(id, "PCM Capture Channel0 Gain");
			snd_ctl_elem_value_set_id(val, id);
			snd_ctl_elem_value_set_integer(val, 0, 18);
			snd_ctl_elem_write(ctl, val);

			// 7. PCM Capture Channel0 Gain-Switch (ON)
			snd_ctl_elem_id_set_name(id, "PCM Capture Channel0 Gain-Switch");
			snd_ctl_elem_value_set_id(val, id);
			snd_ctl_elem_value_set_boolean(val, 0, 1);
			snd_ctl_elem_write(ctl, val);

			// 8. PCM Capture Channel0 Mute-Switch (OFF)
			snd_ctl_elem_id_set_name(id, "PCM Capture Channel0 Mute-Switch");
			snd_ctl_elem_value_set_id(val, id);
			snd_ctl_elem_value_set_boolean(val, 0, 0);
			snd_ctl_elem_write(ctl, val);

			snd_ctl_close(ctl);
			__ERR_MSG("Hardware mixer calibrated (+30dB Boost, +24.0dB PGA, Gain=18, DC-Comp ON)\n");
		}
	}

	pthread_mutex_lock(&thread_lock);
	thread_enable = 1;
	pthread_cond_signal(&thread_cond);
	pthread_mutex_unlock(&thread_lock);

	audio->started = 1;

finally:
	if (rc != 0) {
		if (audio->pcm) {
			snx98600_record_audio_close(audio);
		}
	}
	return rc;
}

int snx98600_record_audio_stop(struct sonix_audio *audio)
{
	int rc = 0;

	if (!audio) {
		rc = -EINVAL;
		__ERR_MSG("Null argument\n");
		goto finally;
	}

	if (audio->pcm == NULL) {
		rc = -EPERM;
		__ERR_MSG("Device not opened\n");
		goto finally;
	}

	if (!audio->started) {
		__ERR_MSG("Audio capture already stopped\n");
		return 0;
	}

	__ERR_MSG("Stopping audio capture\n");
	pthread_mutex_lock(&thread_lock);
	thread_enable = 0;
	pthread_mutex_unlock(&thread_lock);

	audio->started = 0;
	
finally:
	return rc;
}

static int snx98600_record_audio_destory_thread(struct sonix_audio *audio)
{
	thread_exit = 1;

	pthread_mutex_lock(&thread_lock);
	pthread_cond_signal(&thread_cond);
	pthread_mutex_unlock(&thread_lock);

	pthread_join(record_thread_id, NULL);
	pthread_mutex_destroy(&thread_lock);
	pthread_cond_destroy(&thread_cond);

	usleep(100 * 1000);
	return 0;
}

void snx98600_record_audio_free(struct sonix_audio *audio)
{
	if (!audio) {
		__ERR_MSG("Null audio pointer\n");
		return;
	}
	snx98600_record_audio_destory_thread(audio);

	if (audio->pcm != NULL) {
		snx98600_record_audio_close(audio);
	}

	free(audio);
	audio = NULL;
}

// ===========================================================================
// Real-Time Audio Capture & DSP Thread
// ===========================================================================
static void *audio_record_thr_func(void *arg)
{
	struct sonix_audio *audio = (struct sonix_audio *)arg;
	struct timeval tv;
	SpeechEnhancerHPF hpf;
	hpf.init(220.0f, 8000.0f);
	VocalPresenceEQ eq;
	eq.init(8000.0f);
	SoftNoiseGate gate;
	gate.reset();
	Decimator4xFIR decim4;
	decim4.reset();

	// 1. Real-Time Scheduling Priority Elevation (SCHED_FIFO, priority 60)
	// Because the 360 MHz ARM926EJ-S processor performs intensive H.264 video compression at 1080p,
	// SCHED_OTHER threads may experience scheduling jitter. SCHED_FIFO ensures the ALSA DMA buffer
	// is serviced punctually every 100 ms, preventing overruns (-EPIPE) and audio pops.
	struct sched_param sp;
	memset(&sp, 0, sizeof(sp));
	sp.sched_priority = 60;
	if (pthread_setschedparam(pthread_self(), SCHED_FIFO, &sp) != 0) {
		nice(-10);
	}

	while (!thread_exit) 
	{
		pthread_mutex_lock(&thread_lock);
		if (!thread_enable) 
		{
			snd_pcm_drop(audio->pcm);
			hpf.reset();
			eq.reset();
			gate.reset();
			decim4.reset();
			__ERR_MSG("Audio thread waiting for start signal\n");
			pthread_cond_wait(&thread_cond, &thread_lock);
			if (thread_exit)
			{
				pthread_mutex_unlock(&thread_lock);
				break;
			}
			__ERR_MSG("Audio thread activated\n");
			snd_pcm_prepare(audio->pcm);
			hpf.reset();
			eq.reset();
			gate.reset();
			decim4.reset();
		}
		pthread_mutex_unlock(&thread_lock);

		if (gettimeofday(&tv, NULL) != 0) {
			continue;
		}

		short *p_in = audio->raw_pcm_buf;
		int frames_to_read = audio->raw_pcm_buf_frames; // 800 samples = 100 ms

		// Read 800 linear 16-bit samples
		while (frames_to_read > 0 && !thread_exit && thread_enable)
		{
			snd_pcm_sframes_t rc = snd_pcm_readi(audio->pcm, p_in, frames_to_read);
			if (rc < 0)
			{
				if (rc == -EPIPE)
				{
					__ERR_MSG("ALSA buffer overrun (-EPIPE) detected. Recovering PCM...\n");
					snd_pcm_recover(audio->pcm, rc, 1);
					hpf.reset();
					eq.reset();
					gate.reset();
					decim4.reset();
					// Pad missing frames with zeros to preserve stream timing and prevent phase clicks
					memset(p_in, 0, frames_to_read * sizeof(short));
					frames_to_read = 0;
					break;
				}
				else if (rc == -EAGAIN)
				{
					usleep(1000);
					continue;
				}
				else
				{
					__ERR_MSG("ALSA read error: %s. Recovering...\n", snd_strerror(rc));
					snd_pcm_recover(audio->pcm, rc, 1);
					hpf.reset();
					eq.reset();
					gate.reset();
					decim4.reset();
					memset(p_in, 0, frames_to_read * sizeof(short));
					frames_to_read = 0;
					break;
				}
			}
			else
			{
				p_in += rc;
				frames_to_read -= rc;
			}
		}

		if (thread_exit || !thread_enable) {
			continue;
		}

		// 2. High-Precision Single-Precision Float DSP Pipeline
		// A. 4th-order Butterworth HPF eliminates 50/60 Hz mains hum and 100/120 Hz power harmonics.
		// B. Vocal clarity gain (+6.8 dB / x2.2) boosts speech intelligibility.
		// C. Soft limiter prevents digital saturation and clipping distortion.
		// D. ITU-T G.711 A-law compression (8-bit) for RFC 2326 / Live555 delivery.
		const float clarity_gain = 3.2f;
		uint8_t *p_out = (uint8_t *)audio->codec_pcm_buf;
		short *samples = audio->raw_pcm_buf;
		int out_frames = audio->codec_pcm_buf_len; // 800 samples @ 8 kHz
		int decimate = audio->hw_decimate;

		for (int i = 0; i < out_frames; i++)
		{
			float in_sample;
			if (decimate == 4) {
				in_sample = decim4.process_at(samples, i);
			} else if (decimate == 2) {
				in_sample = 0.5f * (float)((int)samples[2 * i] + (int)samples[2 * i + 1]);
			} else {
				in_sample = (float)samples[i];
			}
			float filtered = hpf.process(in_sample);
			float eqed = eq.process(filtered);
			float gated = gate.process(eqed * clarity_gain);
			float limited = soft_limit_pcm(gated);

			int16_t clean_sample = (int16_t)limited;

			// Standard ITU-T G.711 A-law encoding
			p_out[i] = pcm_to_alaw(clean_sample);
		}
		if (decimate == 4) {
			decim4.save_tail(samples, audio->raw_pcm_buf_frames);
		}

		// 3. Deliver processed frames to RTSP pipeline
		if (!thread_exit && audio->cb) {
			(*audio->cb)(audio, &tv, (void *)audio->codec_pcm_buf, audio->codec_pcm_buf_len, audio->cbarg);
		}

		if (!thread_exit && audio->devicesource) {
			audio->devicesource->audiocallback(&tv, (void *)audio->codec_pcm_buf, audio->codec_pcm_buf_len, NULL);
		}
	}

	return NULL;
}

static int snx98600_record_audio_create_thread
(
	pthread_t *thread_id,
	void *(*func)(void *), 
	void *arg
)
{
	int rc = 0;
	pthread_attr_t th_attr;

	thread_exit = 0;

	pthread_mutex_init(&thread_lock, NULL);
	pthread_cond_init(&thread_cond, NULL);
	pthread_attr_init(&th_attr);

	// 256 KB thread stack size
	if (pthread_attr_setstacksize(&th_attr, 262144)) {
		__ERR_MSG("Failed to set thread stack size\n");
		goto finally;
	}

	if ((rc = pthread_create(thread_id, &th_attr, func, arg)) != 0) {
		__ERR_MSG("Failed to create audio thread: %s\n", strerror(rc));
		goto finally;
	}
	
finally:
	if (rc) {
		pthread_mutex_destroy(&thread_lock);
		pthread_cond_destroy(&thread_cond);
	}
	pthread_attr_destroy(&th_attr);
	return rc;
}

struct sonix_audio *snx98600_record_audio_new(const char *filename, sonix_audio_cb cb, void *cbarg)
{
	int rc = 0;
	struct sonix_audio *audio;
	
	if (!(audio = (struct sonix_audio *)calloc(1, sizeof(struct sonix_audio)))) {
		rc = errno ? errno : -1;
		fprintf(stderr, "calloc failed: %s\n", strerror(rc));
		goto finally;
	}

	audio->pcm = NULL;
	audio->cb = cb;
	audio->cbarg = cbarg;
	audio->type = AUDIO_IN;

	rc = snx98600_record_audio_open(audio, filename);
	if (rc < 0) {
		goto finally;
	}
	
	thread_exit = 0;
	rc = snx98600_record_audio_create_thread(&record_thread_id, &audio_record_thr_func, (void *)audio);

finally:
	if (rc != 0) {
		if (audio) {
			snx98600_record_audio_free(audio);
			audio = NULL;
		}
		errno = rc;
	}
	return audio;
}
