/*
 * compat.cpp - Compatibility shims for Sonix SN98600 toolchain / uClibc
 */

#include <stddef.h>
#include <stdlib.h>
#include <signal.h>
#include <unistd.h>
#include <fcntl.h>
#include <stdio.h>
#include <ucontext.h>
#include "include/play_media.h"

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
    if (sp) {
        unsigned long *stack = (unsigned long *)sp;
        fprintf(stderr, "[STACK BACKTRACE]:\n");
        for (int i = 0; i < 64; ++i) {
            unsigned long val = stack[i];
            if (val >= 0x2a000000 && val < 0x2a130000) {
                fprintf(stderr, "  frame #%d: 0x%lx (offset 0x%lx)\n", i, val, val - 0x2a000000);
            }
        }
    }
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

__attribute__((constructor))
static void init_segfault_handler() {
    struct sigaction sa;
    sa.sa_flags = SA_SIGINFO;
    sigemptyset(&sa.sa_mask);
    sa.sa_sigaction = segfault_handler;
    sigaction(SIGSEGV, &sa, NULL);
}

extern "C" {
    /* Provide __ctype_b for libasound.so (uClibc 0.9.33 compatibility) */
    extern const unsigned short *__C_ctype_b;
    extern const short *__C_ctype_tolower;
    extern const short *__C_ctype_toupper;

    __attribute__((weak)) const unsigned short *__ctype_b = NULL;
    __attribute__((weak)) const short *__ctype_tolower = NULL;
    __attribute__((weak)) const short *__ctype_toupper = NULL;

    __attribute__((constructor(101)))
    static void init_ctype_compat() {
        if (!__ctype_b) {
            __ctype_b = __C_ctype_b;
        }
        if (!__ctype_tolower) {
            __ctype_tolower = __C_ctype_tolower;
        }
        if (!__ctype_toupper) {
            __ctype_toupper = __C_ctype_toupper;
        }
    }

    /* Compatibility for older uClibc runtime without secure_getenv */
    char *secure_getenv(const char *name) {
        return getenv(name);
    }

    /* Stubs for play_media (not used for live camera RTSP streaming) */
    p_play_source create_playing(const char *filename) { (void)filename; return NULL; }
    int read_playing_data(p_play_source play, void **data, int *size) { (void)play; (void)data; (void)size; return TYPE_NONE; }
    void reset_read_playing_data(void *data) { (void)data; }
    void set_playing_time(p_play_source play, int time) { (void)play; (void)time; }
    void destory_playing(p_play_source play) { (void)play; }
    enum AV_CODEC read_playing_av_type(p_play_source play, int type) { (void)play; (void)type; return AV_CODEC_UNKNOWN; }
    int read_playing_video_resolution(p_play_source play, int *width, int *height) { (void)play; (void)width; (void)height; return -1; }
    int read_playing_video_frames_num(p_play_source play, int *frames_num) { (void)play; (void)frames_num; return -1; }
    int read_playing_video_fps(p_play_source play, int *fps) { (void)play; (void)fps; return -1; }
}
