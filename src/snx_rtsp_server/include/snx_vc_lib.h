#ifndef __SNX_VC_LIB_H__
#define __SNX_VC_LIB_H__

#include <stddef.h>
#include <sys/time.h>
#include <linux/videodev2.h>

#ifndef V4L2_PIX_FMT_SNX420
#define V4L2_PIX_FMT_SNX420 v4l2_fourcc('S', '4', '2', '0')
#endif

#ifdef __cplusplus
extern "C" {
#endif

struct snx_buffer {
    void *start;
    size_t length;
};

/* Em sistemas Linux 32-bit (kernel 2.6.35), timeval possui exatamente 8 bytes (2x int 32-bit) */
struct snx_timeval32 {
    int tv_sec;
    int tv_usec;
};

struct snx_m2m {
    char isp_dev[12];        // 0..11
    char codec_dev[12];      // 12..23
    char ds_dev_name[68];    // 24..91
    char pad1[12];           // 92..103
    int isp_fd;              // 104 (0x68)
    int codec_fd;            // 108 (0x6c)
    int dec_fd;              // 112 (0x70)
    int flags;               // 116 (0x74)
    int m2m;                 // 120 (0x78)
    int scale;               // 124 (0x7c)
    int reserved2;           // 128 (0x80)
    struct snx_timeval32 timestamp; // 132..139 (0x84, exatamente 8 bytes)
    int width;               // 140 (0x8c)
    int height;              // 144 (0x90)
    int isp_fps;             // 148 (0x94)
    int codec_fps;           // 152 (0x98)
    int bit_rate;            // 156 (0x9c)
    int qp;                  // 160 (0xa0)
    int gop;                 // 164 (0xa4)
    int m2m_buffers;         // 168 (0xa8)
    int ds_font_num;         // 172 (0xac)
    int dyn_fps_en;          // 176 (0xb0)
    struct snx_buffer *isp_buffers; // 180 (0xb4)
    struct snx_buffer *cap_buffers; // 184 (0xb8)
    char pad4[16];           // 188..203
    int cap_index;           // 204 (0xcc)
    int cap_bytesused;       // 208 (0xd0)
    int isp_index;           // 212 (0xd4)
    char pad5[12];           // 216..227
    unsigned int isp_fmt;    // 228 (0xe4)
    char pad6[4];            // 232..235
    unsigned int codec_fmt;  // 236 (0xec)
    char pad7[8];            // 240..247
    unsigned int out_mem;    // 248 (0xf8)
    unsigned int isp_mem;    // 252 (0xfc)
    char pad8[108];          // 256..363 (total 364 bytes)
};

int snx_open_device(const char *device_name);
int snx_codec_init(struct snx_m2m *m2m);
int snx_codec_start(struct snx_m2m *m2m);
int snx_codec_read(struct snx_m2m *m2m);
int snx_codec_reset(struct snx_m2m *m2m);
int snx_codec_stop(struct snx_m2m *m2m);
int snx_codec_uninit(struct snx_m2m *m2m);
int snx_codec_set_qp(struct snx_m2m *m2m, int qp);

#ifdef __cplusplus
}
#endif

#endif /* __SNX_VC_LIB_H__ */
