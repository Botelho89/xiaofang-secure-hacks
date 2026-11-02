/* ==============================================================================
 * snx_snapshot - Lightweight Hardware JPEG Snapshot Utility (Sonix SN98660)
 * ==============================================================================
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <fcntl.h>
#include <unistd.h>
#include <errno.h>
#include <linux/videodev2.h>
#include "snx_vc_lib.h"
#include "isp_lib_api.h"

int main(int argc, char **argv) {
    const char *outfile = (argc > 1) ? argv[1] : "/tmp/preview.jpg";
    int width = (argc > 2) ? atoi(argv[2]) : 1280;
    int height = (argc > 3) ? atoi(argv[3]) : 720;

    char tmp_file[512];
    snprintf(tmp_file, sizeof(tmp_file), "%s.tmp", outfile);

    struct snx_m2m m2m;
    memset(&m2m, 0, sizeof(m2m));

    strcpy(m2m.isp_dev, "/dev/video0");
    m2m.isp_fmt = V4L2_PIX_FMT_SNX420;
    m2m.isp_mem = V4L2_MEMORY_MMAP;
    m2m.out_mem = V4L2_MEMORY_USERPTR;

    strcpy(m2m.codec_dev, "/dev/video2");
    m2m.codec_fmt = V4L2_PIX_FMT_MJPEG;
    m2m.width = width;
    m2m.height = height;
    m2m.scale = 1;
    m2m.codec_fps = 5;
    m2m.isp_fps = 25;
    m2m.qp = 60;
    m2m.m2m_buffers = 2;
    m2m.m2m = 1;

    m2m.isp_fd = snx_open_device(m2m.isp_dev);
    if (m2m.isp_fd < 0) {
        fprintf(stderr, "Failed to open %s: %s\n", m2m.isp_dev, strerror(errno));
        return 1;
    }

    int ret = snx_isp_init(&m2m);
    if (ret != 0) {
        fprintf(stderr, "snx_isp_init failed: %d\n", ret);
        close(m2m.isp_fd);
        return 1;
    }

    m2m.codec_fd = snx_open_device(m2m.codec_dev);
    if (m2m.codec_fd < 0) {
        fprintf(stderr, "Failed to open %s: %s\n", m2m.codec_dev, strerror(errno));
        snx_isp_uninit(&m2m);
        close(m2m.isp_fd);
        return 1;
    }

    ret = snx_codec_init(&m2m);
    if (ret != 0) {
        fprintf(stderr, "snx_codec_init failed: %d\n", ret);
        close(m2m.codec_fd);
        snx_isp_uninit(&m2m);
        close(m2m.isp_fd);
        return 1;
    }

    snx_codec_set_qp(&m2m, V4L2_CID_JPEG_COMPRESSION_QUALITY);

    ret = snx_isp_start(&m2m);
    if (ret != 0) {
        fprintf(stderr, "snx_isp_start failed: %d\n", ret);
        snx_codec_uninit(&m2m);
        snx_isp_uninit(&m2m);
        close(m2m.codec_fd);
        close(m2m.isp_fd);
        return 1;
    }

    ret = snx_codec_start(&m2m);
    if (ret != 0) {
        fprintf(stderr, "snx_codec_start failed: %d\n", ret);
        snx_isp_stop(&m2m);
        snx_codec_uninit(&m2m);
        snx_isp_uninit(&m2m);
        close(m2m.codec_fd);
        close(m2m.isp_fd);
        return 1;
    }

    int saved = 0;
    for (int i = 0; i < 6; i++) {
        ret = snx_codec_read(&m2m);
        if (ret == 0 && m2m.cap_bytesused > 0 && i >= 1) {
            FILE *fp = fopen(tmp_file, "wb");
            if (fp) {
                fwrite(m2m.cap_buffers[m2m.cap_index].start, 1, m2m.cap_bytesused, fp);
                fclose(fp);
                rename(tmp_file, outfile);
                saved = 1;
                break;
            }
        }
        snx_codec_reset(&m2m);
        usleep(40000);
    }

    snx_codec_stop(&m2m);
    snx_isp_stop(&m2m);
    snx_codec_uninit(&m2m);
    snx_isp_uninit(&m2m);
    close(m2m.codec_fd);
    close(m2m.isp_fd);

    return saved ? 0 : 2;
}
