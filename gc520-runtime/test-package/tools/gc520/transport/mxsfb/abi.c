/* SPDX-License-Identifier: MIT */
#include "mxsfb.h"
#include <stddef.h>
#include "../tests/abi.c"
_Static_assert(sizeof(struct drm_mode_create_dumb)==32,"CREATE_DUMB ABI");
_Static_assert(offsetof(struct drm_mode_create_dumb,size)==24,"CREATE_DUMB size offset");
_Static_assert(sizeof(struct drm_mode_map_dumb)==16,"MAP_DUMB ABI");
_Static_assert(offsetof(struct drm_mode_map_dumb,offset)==8,"MAP_DUMB offset ABI");
_Static_assert(sizeof(struct drm_mode_destroy_dumb)==4,"DESTROY_DUMB ABI");
_Static_assert(sizeof(struct drm_get_cap)==16,"GET_CAP ABI");
_Static_assert(DRM_IOCTL_MODE_CREATE_DUMB==0xc02064b2ul,"CREATE_DUMB ioctl");
_Static_assert(DRM_IOCTL_MODE_MAP_DUMB==0xc01064b3ul,"MAP_DUMB ioctl");
_Static_assert(DRM_IOCTL_MODE_DESTROY_DUMB==0xc00464b4ul,"DESTROY_DUMB ioctl");
