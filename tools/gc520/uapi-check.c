/* SPDX-License-Identifier: MIT */
#include <stdio.h>
#include "etnaviv_drm.h"
int main(void) { printf("%zu %#lx\n", sizeof(struct drm_etnaviv_param), (unsigned long)DRM_IOCTL_ETNAVIV_GET_PARAM); }
