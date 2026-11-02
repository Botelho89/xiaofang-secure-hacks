/* ==============================================================================
 * audio_diag.cpp - Low-level ALSA Mixer Diagnostic & Control Utility
 * ==============================================================================
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <alsa/asoundlib.h>

extern "C" {
int snx_audio_mic_vol_set(int dev, int vol);
int snx_audio_mic_vol_set_mute(int dev, int mute);
int snx_audio_mic_vol_get(int dev, int *vol);
int snx_audio_mic_vol_get_mute(int dev, int *mute);
}

static int set_ctl(const char *name, long val) {
    snd_ctl_t *handle;
    if (snd_ctl_open(&handle, "hw:0", 0) < 0) return -1;

    snd_ctl_elem_id_t *id;
    snd_ctl_elem_info_t *info;
    snd_ctl_elem_value_t *cval;

    snd_ctl_elem_id_alloca(&id);
    snd_ctl_elem_info_alloca(&info);
    snd_ctl_elem_value_alloca(&cval);

    snd_ctl_elem_id_set_interface(id, SND_CTL_ELEM_IFACE_MIXER);
    snd_ctl_elem_id_set_name(id, name);

    snd_ctl_elem_info_set_id(info, id);
    if (snd_ctl_elem_info(handle, info) < 0) {
        snd_ctl_close(handle);
        return -1;
    }

    snd_ctl_elem_value_set_id(cval, id);
    snd_ctl_elem_type_t type = snd_ctl_elem_info_get_type(info);

    if (type == SND_CTL_ELEM_TYPE_INTEGER) {
        snd_ctl_elem_value_set_integer(cval, 0, val);
    } else if (type == SND_CTL_ELEM_TYPE_BOOLEAN) {
        snd_ctl_elem_value_set_boolean(cval, 0, val ? 1 : 0);
    } else if (type == SND_CTL_ELEM_TYPE_ENUMERATED) {
        snd_ctl_elem_value_set_enumerated(cval, 0, (unsigned int)val);
    }

    int res = snd_ctl_elem_write(handle, cval);
    snd_ctl_close(handle);
    return res;
}

int main(int argc, char **argv) {
    if (argc > 1) {
        for (int i = 1; i < argc; i++) {
            if (strcmp(argv[i], "--set-ctl") == 0 && i + 2 < argc) {
                const char *ctl = argv[++i];
                long val = atol(argv[++i]);
                set_ctl(ctl, val);
            } else if (strcmp(argv[i], "--unmute") == 0) {
                snx_audio_mic_vol_set_mute(0, 0);
                set_ctl("PCM Capture Channel0 Mute-Switch", 0);
                set_ctl("PCM Capture Channel0 Gain-Switch", 1);
            } else if (strcmp(argv[i], "--set-vol") == 0 && i + 1 < argc) {
                long vol = atol(argv[++i]);
                snx_audio_mic_vol_set(0, vol);
                set_ctl("PCM Capture Channel0 Gain", vol);
            }
        }
    }
    return 0;
}
