#ifndef __ISP_LIB_API_H__
#define __ISP_LIB_API_H__

#include <stddef.h>
#include <linux/videodev2.h>
#include "snx_vc_lib.h"

#ifdef __cplusplus
extern "C" {
#endif

int snx_isp_init(struct snx_m2m *m2m);
int snx_isp_start(struct snx_m2m *m2m);
int snx_isp_read(struct snx_m2m *m2m);
int snx_isp_reset(struct snx_m2m *m2m);
int snx_isp_stop(struct snx_m2m *m2m);
int snx_isp_uninit(struct snx_m2m *m2m);

#ifdef __cplusplus
}
#endif

#endif /* __ISP_LIB_API_H__ */
