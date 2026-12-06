/* SPDX-License-Identifier: MIT */
#include "le2d_transport.h"
#include "linux/sync_file.h"
#include <stddef.h>
_Static_assert(sizeof(void *)==8,"64-bit native or ARM64 only");
_Static_assert(sizeof(struct drm_etnaviv_gem_submit)==72,"submit ABI");
_Static_assert(offsetof(struct drm_etnaviv_gem_submit,stream)==40,"stream offset");
_Static_assert(offsetof(struct drm_etnaviv_gem_submit,fence_fd)==52,"fence offset");
_Static_assert(sizeof(struct drm_etnaviv_gem_submit_bo)==16,"BO ABI");
_Static_assert(sizeof(struct drm_etnaviv_gem_submit_reloc)==24,"reloc ABI");
_Static_assert(offsetof(struct drm_etnaviv_gem_submit_reloc,reloc_offset)==8,"reloc offset");
_Static_assert(sizeof(struct drm_etnaviv_gem_cpu_prep)==24,"prep ABI");
_Static_assert(sizeof(struct drm_etnaviv_param)==16,"param ABI");
_Static_assert(sizeof(struct sync_file_info)==56,"syncfile ABI");
_Static_assert(ETNA_PIPE_2D==1,"exec state");
_Static_assert(DRM_IOCTL_ETNAVIV_GEM_SUBMIT==0xc0486446ul,"ioctl wire encoding");
_Static_assert(LE2D_READ==ETNA_SUBMIT_BO_READ,"read access map");
_Static_assert(LE2D_WRITE==ETNA_SUBMIT_BO_WRITE,"write access map");
_Static_assert(sizeof(struct drm_version)==64,"DRM version ABI");
_Static_assert(offsetof(struct drm_version,name)==24,"DRM name pointer ABI");
