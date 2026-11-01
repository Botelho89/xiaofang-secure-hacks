#ifndef __SNX_RC_LIB_H__
#define __SNX_RC_LIB_H__

#include <stddef.h>
#include "snx_vc_lib.h"

#ifdef __cplusplus
extern "C" {
#endif

#define SNX_RC_INIT 0

struct snx_mroi {
    int weight;       // 0x00
    int qp;           // 0x04
    int pos_x;        // 0x08
    int pos_y;        // 0x0c
    int dim_x;        // 0x10
    int dim_y;        // 0x14
    int ext_size;     // 0x18
    int reserved;     // 0x1c
};

struct snx_rc {
    int codec_fd;            // 0
    int width;               // 4
    int height;              // 8
    int gop;                 // 12
    int reserved1;           // 16
    int Targetbitrate;       // 20
    char pad1[32];           // 24..55
    int framerate;           // 56 (0x38)
    int reinit;              // 60 (0x3c)
    char pad2[392];          // 64..455
    struct snx_mroi mroi_region[8]; // 456..711
    char pad3[396];          // 712..1107 (total 1108 bytes)
};

int snx_codec_rc_init(struct snx_rc *rc, int flag);
int snx_codec_rc_update(struct snx_m2m *m2m, struct snx_rc *rc);
int snx_codec_rc_uninit(struct snx_rc *rc);
int snx_codec_mroi_enable(struct snx_m2m *m2m, int enable);
int snx_codec_mroi_set_region_attr(struct snx_m2m *m2m, struct snx_rc *rc, int num);

#ifdef __cplusplus
}
#endif

#endif /* __SNX_RC_LIB_H__ */
