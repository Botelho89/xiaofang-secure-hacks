#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <fcntl.h>
#include <sys/ioctl.h>
#include <signal.h>
#include <ucontext.h>
#include <alsa/asoundlib.h>

static void segfault_handler(int sig, siginfo_t *si, void *ctx) {
    ucontext_t *uc = (ucontext_t *)ctx;
    unsigned long pc = 0, lr = 0, sp = 0;
#if defined(__arm__)
    pc = uc->uc_mcontext.arm_pc;
    lr = uc->uc_mcontext.arm_lr;
    sp = uc->uc_mcontext.arm_sp;
#endif
    fprintf(stderr, "\n[CRASH] Caught SIGSEGV at address %p (PC=0x%lx, LR=0x%lx, SP=0x%lx)\n", 
            si->si_addr, pc, lr, sp);
    int fd = open("/proc/self/maps", O_RDONLY);
    if (fd >= 0) {
        char buf[1024];
        int n;
        while ((n = read(fd, buf, sizeof(buf))) > 0) {
            write(2, buf, n);
        }
        close(fd);
    }
    _exit(1);
}

__attribute__((constructor(100)))
static void init_segfault_handler() {
    struct sigaction sa;
    sa.sa_flags = SA_SIGINFO;
    sigemptyset(&sa.sa_mask);
    sa.sa_sigaction = segfault_handler;
    sigaction(SIGSEGV, &sa, NULL);
}

static unsigned long isqrt(unsigned long long n) {
    unsigned long long root = 0, bit;
    for (bit = 1ULL << 62; bit > 0; bit >>= 2) {
        if (n >= root + bit) {
            n -= root + bit;
            root = (root >> 1) + bit;
        } else {
            root >>= 1;
        }
    }
    return (unsigned long)root;
}

/* Sonix hardware audio library prototypes */
extern "C" {
int snx_audio_mic_vol_set(int dev, int vol);
int snx_audio_mic_vol_set_mute(int dev, int mute);
int snx_audio_mic_vol_get(int dev, int *vol);
int snx_audio_mic_vol_get_mute(int dev, int *mute);
int snx_audio_mic_vol_get_items(int dev, int *items);

int snx_audio_spk_vol_set(int dev, int vol);
int snx_audio_spk_vol_set_mute(int dev, int mute);
int snx_audio_spk_vol_get(int dev, int *vol);
int snx_audio_spk_vol_get_mute(int dev, int *mute);

/* uClibc compatibility shims */
extern const unsigned short *__C_ctype_b;
extern const short *__C_ctype_tolower;
extern const short *__C_ctype_toupper;
__attribute__((weak)) const unsigned short *__ctype_b = NULL;
__attribute__((weak)) const short *__ctype_tolower = NULL;
__attribute__((weak)) const short *__ctype_toupper = NULL;

__attribute__((constructor(101)))
static void init_ctype_compat() {
    if (!__ctype_b) __ctype_b = __C_ctype_b;
    if (!__ctype_tolower) __ctype_tolower = __C_ctype_tolower;
    if (!__ctype_toupper) __ctype_toupper = __C_ctype_toupper;
}

char *secure_getenv(const char *name) {
    return getenv(name);
}
}

/* Helper to dump all ALSA controls on a card */
static void dump_alsa_controls(const char *card_name) {
    snd_ctl_t *handle;
    int err;
    snd_ctl_card_info_t *info;
    snd_ctl_elem_list_t *list;

    printf("\n=== [ALSA CONTROLS ON %s] ===\n", card_name);
    if ((err = snd_ctl_open(&handle, card_name, 0)) < 0) {
        printf("Failed to open control '%s': %s\n", card_name, snd_strerror(err));
        return;
    }

    snd_ctl_card_info_alloca(&info);
    if ((err = snd_ctl_card_info(handle, info)) >= 0) {
        printf("Card: %s (%s)\n", snd_ctl_card_info_get_id(info), snd_ctl_card_info_get_name(info));
    }

    snd_ctl_elem_list_alloca(&list);
    if ((err = snd_ctl_elem_list(handle, list)) < 0) {
        printf("Failed to get element list: %s\n", snd_strerror(err));
        snd_ctl_close(handle);
        return;
    }

    int count = snd_ctl_elem_list_get_count(list);
    printf("Total control elements: %d\n", count);
    if (snd_ctl_elem_list_alloc_space(list, count) < 0) {
        snd_ctl_close(handle);
        return;
    }
    snd_ctl_elem_list(handle, list);

    for (int i = 0; i < count; i++) {
        snd_ctl_elem_id_t *id;
        snd_ctl_elem_info_t *elem_info;
        snd_ctl_elem_value_t *elem_val;

        snd_ctl_elem_id_alloca(&id);
        snd_ctl_elem_info_alloca(&elem_info);
        snd_ctl_elem_value_alloca(&elem_val);

        snd_ctl_elem_list_get_id(list, i, id);
        snd_ctl_elem_info_set_id(elem_info, id);
        snd_ctl_elem_value_set_id(elem_val, id);

        if (snd_ctl_elem_info(handle, elem_info) < 0) continue;
        snd_ctl_elem_read(handle, elem_val);

        snd_ctl_elem_type_t type = snd_ctl_elem_info_get_type(elem_info);
        const char *name = snd_ctl_elem_id_get_name(id);
        int numid = snd_ctl_elem_id_get_numid(id);

        printf("  [%2d] numid=%-2d '%s' (type: %s) -> ", i, numid, name, snd_ctl_elem_type_name(type));

        if (type == SND_CTL_ELEM_TYPE_INTEGER) {
            long val = snd_ctl_elem_value_get_integer(elem_val, 0);
            long min = snd_ctl_elem_info_get_min(elem_info);
            long max = snd_ctl_elem_info_get_max(elem_info);
            long step = snd_ctl_elem_info_get_step(elem_info);
            printf("val=%ld [min=%ld, max=%ld, step=%ld]\n", val, min, max, step);
        } else if (type == SND_CTL_ELEM_TYPE_BOOLEAN) {
            int val = snd_ctl_elem_value_get_boolean(elem_val, 0);
            printf("bool=%s\n", val ? "ON" : "OFF");
        } else if (type == SND_CTL_ELEM_TYPE_ENUMERATED) {
            unsigned int val = snd_ctl_elem_value_get_enumerated(elem_val, 0);
            int items = snd_ctl_elem_info_get_items(elem_info);
            snd_ctl_elem_info_set_item(elem_info, val);
            snd_ctl_elem_info(handle, elem_info);
            printf("enum=%u/%d ('%s')\n", val, items, snd_ctl_elem_info_get_item_name(elem_info));
            if (strcmp(name, "SIG Capture PGA") == 0 || strcmp(name, "SIG Capture Boost") == 0) {
                printf("       Available options:\n");
                for (int it = 0; it < items; it++) {
                    snd_ctl_elem_info_set_item(elem_info, it);
                    snd_ctl_elem_info(handle, elem_info);
                    printf("         [%2d] '%s'%s\n", it, snd_ctl_elem_info_get_item_name(elem_info), (it == val) ? "  <-- CURRENT" : "");
                }
            }
        } else {
            printf("other\n");
        }
    }

    snd_ctl_close(handle);
}

/* Helper to set an integer or boolean control directly by name */
static int set_alsa_control(const char *card_name, const char *control_name, long val) {
    snd_ctl_t *handle;
    int err;
    if ((err = snd_ctl_open(&handle, card_name, 0)) < 0) return err;

    snd_ctl_elem_id_t *id;
    snd_ctl_elem_info_t *elem_info;
    snd_ctl_elem_value_t *elem_val;

    snd_ctl_elem_id_alloca(&id);
    snd_ctl_elem_info_alloca(&elem_info);
    snd_ctl_elem_value_alloca(&elem_val);

    snd_ctl_elem_id_set_interface(id, SND_CTL_ELEM_IFACE_MIXER);
    snd_ctl_elem_id_set_name(id, control_name);

    snd_ctl_elem_info_set_id(elem_info, id);
    if ((err = snd_ctl_elem_info(handle, elem_info)) < 0) {
        printf("Failed to find control '%s': %s\n", control_name, snd_strerror(err));
        snd_ctl_close(handle);
        return err;
    }

    snd_ctl_elem_value_set_id(elem_val, id);
    snd_ctl_elem_type_t type = snd_ctl_elem_info_get_type(elem_info);

    if (type == SND_CTL_ELEM_TYPE_INTEGER) {
        snd_ctl_elem_value_set_integer(elem_val, 0, val);
    } else if (type == SND_CTL_ELEM_TYPE_BOOLEAN) {
        snd_ctl_elem_value_set_boolean(elem_val, 0, val ? 1 : 0);
    } else if (type == SND_CTL_ELEM_TYPE_ENUMERATED) {
        snd_ctl_elem_value_set_enumerated(elem_val, 0, (unsigned int)val);
    }

    if ((err = snd_ctl_elem_write(handle, elem_val)) < 0) {
        printf("Failed to write '%s': %s\n", control_name, snd_strerror(err));
    } else {
        printf("Successfully set '%s' to %ld\n", control_name, val);
    }

    snd_ctl_close(handle);
    return err;
}

/* Write WAV Header */
static void write_wav_header(FILE *fp, int sample_rate, int bits, int channels, int data_bytes) {
    int byte_rate = sample_rate * channels * (bits / 8);
    int block_align = channels * (bits / 8);
    int chunk_size = 36 + data_bytes;

    fseek(fp, 0, SEEK_SET);
    fwrite("RIFF", 1, 4, fp);
    fwrite(&chunk_size, 4, 1, fp);
    fwrite("WAVE", 1, 4, fp);
    fwrite("fmt ", 1, 4, fp);
    int subchunk1_size = 16;
    short audio_format = 1; // PCM
    fwrite(&subchunk1_size, 4, 1, fp);
    fwrite(&audio_format, 2, 1, fp);
    short ch = channels;
    fwrite(&ch, 2, 1, fp);
    fwrite(&sample_rate, 4, 1, fp);
    fwrite(&byte_rate, 4, 1, fp);
    short ba = block_align;
    fwrite(&ba, 2, 1, fp);
    short b = bits;
    fwrite(&b, 2, 1, fp);
    fwrite("data", 1, 4, fp);
    fwrite(&data_bytes, 4, 1, fp);
}

/* Record PCM and analyze acoustic audio levels */
static void record_and_analyze(const char *pcm_name, int duration_sec, const char *wav_path) {
    snd_pcm_t *pcm = NULL;
    int err;
    unsigned int rate = 8000;
    int channels = 1;

    printf("\n=== [RECORDING AND ANALYZING AUDIO] ===\n");
    printf("Opening PCM device: '%s' (%u Hz, %d ch, S16_LE)...\n", pcm_name, rate, channels);

    if ((err = snd_pcm_open(&pcm, pcm_name, SND_PCM_STREAM_CAPTURE, 0)) < 0) {
        printf("Error: snd_pcm_open failed for '%s': %s\n", pcm_name, snd_strerror(err));
        return;
    }

    snd_pcm_hw_params_t *params;
    snd_pcm_hw_params_alloca(&params);
    snd_pcm_hw_params_any(pcm, params);
    snd_pcm_hw_params_set_access(pcm, params, SND_PCM_ACCESS_RW_INTERLEAVED);
    snd_pcm_hw_params_set_format(pcm, params, SND_PCM_FORMAT_S16_LE);
    snd_pcm_hw_params_set_channels(pcm, params, channels);
    snd_pcm_hw_params_set_rate_near(pcm, params, &rate, 0);

    snd_pcm_uframes_t frames = 256;
    snd_pcm_hw_params_set_period_size_near(pcm, params, &frames, 0);

    if ((err = snd_pcm_hw_params(pcm, params)) < 0) {
        printf("Error: snd_pcm_hw_params failed: %s\n", snd_strerror(err));
        snd_pcm_close(pcm);
        return;
    }

    FILE *wav_fp = NULL;
    if (wav_path) {
        wav_fp = fopen(wav_path, "wb");
        if (wav_fp) {
            write_wav_header(wav_fp, rate, 16, channels, 0);
            printf("Saving WAV recording to: %s\n", wav_path);
        }
    }

    int total_frames_to_read = rate * duration_sec;
    short buffer[256];
    long long total_samples = 0;
    long long zero_samples = 0;
    short min_sample = 32767;
    short max_sample = -32768;
    double sum_squares = 0.0;
    int total_bytes = 0;

    printf("Recording for %d seconds... speak or play sound near the camera!\n", duration_sec);

    int read_frames_accum = 0;
    while (read_frames_accum < total_frames_to_read) {
        int to_read = (total_frames_to_read - read_frames_accum > 256) ? 256 : (total_frames_to_read - read_frames_accum);
        int r = snd_pcm_readi(pcm, buffer, to_read);
        if (r == -EPIPE) {
            snd_pcm_prepare(pcm);
            continue;
        } else if (r < 0) {
            printf("PCM read error: %s\n", snd_strerror(r));
            break;
        }

        read_frames_accum += r;
        total_samples += r;

        double block_sum_sq = 0.0;
        for (int i = 0; i < r; i++) {
            short s = buffer[i];
            if (s == 0) zero_samples++;
            if (s < min_sample) min_sample = s;
            if (s > max_sample) max_sample = s;
            block_sum_sq += (double)s * (double)s;
            sum_squares += (double)s * (double)s;
        }

        if (wav_fp) {
            fwrite(buffer, sizeof(short), r, wav_fp);
            total_bytes += r * sizeof(short);
        }

        /* Print real-time audio meter every ~0.25s */
        if (read_frames_accum % 2000 < 256) {
            unsigned long block_rms = isqrt((unsigned long long)(block_sum_sq / r));
            int meter_len = (int)(block_rms / 100);
            if (meter_len > 40) meter_len = 40;
            printf("\r[%3.1fs] RMS:%6lu |", (double)read_frames_accum / rate, block_rms);
            for (int m = 0; m < meter_len; m++) printf("#");
            for (int m = meter_len; m < 40; m++) printf(" ");
            printf("| (min:%6d, max:%6d)", min_sample, max_sample);
            fflush(stdout);
        }
    }

    printf("\n");

    if (wav_fp) {
        write_wav_header(wav_fp, rate, 16, channels, total_bytes);
        fclose(wav_fp);
        printf("WAV file written successfully (%d bytes).\n", total_bytes);
    }

    snd_pcm_close(pcm);

    unsigned long overall_rms = (total_samples > 0) ? isqrt((unsigned long long)(sum_squares / total_samples)) : 0;
    double zero_pct = (total_samples > 0) ? ((double)zero_samples * 100.0 / total_samples) : 100.0;

    printf("\n--- [AUDIO ANALYSIS RESULTS] ---\n");
    printf("Total Samples Captured : %lld\n", total_samples);
    printf("Sample Range           : [%d .. %d]\n", min_sample, max_sample);
    printf("Zero Samples           : %lld (%.2f%%)\n", zero_samples, zero_pct);
    printf("Overall RMS Energy     : %lu\n", overall_rms);

    if (overall_rms < 10.0 && zero_pct > 99.0) {
        printf("===> [DIAGNOSIS]: SILENCE! Microphone is NOT capturing analog audio (hardware muted, gain 0, or GPIO disabled)!\n");
    } else {
        printf("===> [DIAGNOSIS]: ACTIVE AUDIO CAPTURED! Microphone is functional and hearing real sound!\n");
    }
}

int main(int argc, char **argv) {
    printf("====================================================\n");
    printf("  Xiaomi XiaoFang (Sonix SN98600) Audio Diagnoser   \n");
    printf("====================================================\n");

    /* 1. Query Sonix proprietary libsnx_audio */
    printf("\n=== [SONIX HARDWARE AUDIO STATUS] ===\n");
    int mic_vol = -1, mic_mute = -1, mic_items = -1;
    int spk_vol = -1, spk_mute = -1;
    if (snx_audio_mic_vol_get_items(0, &mic_items) == 0) {
        printf("snx_audio_mic_vol_get_items(0) = %d\n", mic_items);
    } else {
        printf("snx_audio_mic_vol_get_items(0) : FAILED\n");
    }

    if (snx_audio_mic_vol_get(0, &mic_vol) == 0) {
        printf("Current MIC Volume     : %d\n", mic_vol);
    } else {
        printf("Current MIC Volume     : FAILED to get\n");
    }

    if (snx_audio_mic_vol_get_mute(0, &mic_mute) == 0) {
        printf("Current MIC Mute state : %s (%d)\n", mic_mute ? "MUTED" : "UNMUTED", mic_mute);
    } else {
        printf("Current MIC Mute state : FAILED to get\n");
    }

    if (snx_audio_spk_vol_get(0, &spk_vol) == 0) {
        printf("Current SPK Volume     : %d\n", spk_vol);
    }
    if (snx_audio_spk_vol_get_mute(0, &spk_mute) == 0) {
        printf("Current SPK Mute state : %s (%d)\n", spk_mute ? "MUTED" : "UNMUTED", spk_mute);
    }

    /* Process commands */
    if (argc > 1) {
        for (int i = 1; i < argc; i++) {
            if (strcmp(argv[i], "--dump-controls") == 0) {
                dump_alsa_controls("hw:0");
            } else if (strcmp(argv[i], "--unmute") == 0) {
                printf("[ACTION] Unmuting MIC via Sonix API...\n");
                int r = snx_audio_mic_vol_set_mute(0, 0);
                printf("  snx_audio_mic_vol_set_mute(0, 0) returned %d\n", r);
                set_alsa_control("hw:0", "PCM Capture Channel0 Mute-Switch", 0);
                set_alsa_control("hw:0", "PCM Capture Channel0 Gain-Switch", 1);
            } else if (strcmp(argv[i], "--set-vol") == 0 && i + 1 < argc) {
                int target_vol = atoi(argv[++i]);
                printf("[ACTION] Setting MIC volume to %d...\n", target_vol);
                int r = snx_audio_mic_vol_set(0, target_vol);
                printf("  snx_audio_mic_vol_set(0, %d) returned %d\n", target_vol, r);
                set_alsa_control("hw:0", "PCM Capture Channel0 Gain", target_vol);
            } else if (strcmp(argv[i], "--set-ctl") == 0 && i + 2 < argc) {
                const char *ctl = argv[++i];
                long val = atol(argv[++i]);
                set_alsa_control("hw:0", ctl, val);
            } else if (strcmp(argv[i], "--record") == 0 && i + 1 < argc) {
                const char *wav_file = argv[++i];
                int sec = (i + 1 < argc && argv[i+1][0] != '-') ? atoi(argv[++i]) : 3;
                record_and_analyze("hw:0,0", sec, wav_file);
            } else if (strcmp(argv[i], "--record-pcm") == 0 && i + 2 < argc) {
                const char *pcm_dev = argv[++i];
                const char *wav_file = argv[++i];
                int sec = (i + 1 < argc && argv[i+1][0] != '-') ? atoi(argv[++i]) : 3;
                record_and_analyze(pcm_dev, sec, wav_file);
            }
        }
    } else {
        dump_alsa_controls("hw:0");
        record_and_analyze("hw:0,0", 3, "/tmp/mic_test.wav");
    }

    return 0;
}
