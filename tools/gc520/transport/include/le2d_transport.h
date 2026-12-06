/* SPDX-License-Identifier: MIT */
#ifndef LE2D_TRANSPORT_H
#define LE2D_TRANSPORT_H
#include "lumenos_etna2d.h"
#include <stdint.h>
#include <stddef.h>
/* Raw pinned kernel UAPI retains __user; installed userspace headers strip it.
 * Erase only that annotation during this include, without modifying the pin. */
#ifndef __user
#define __user
#define LT_DEFINED_USER_ANNOTATION
#endif
#include "drm/etnaviv_drm.h"
#ifdef LT_DEFINED_USER_ANNOTATION
#undef __user
#undef LT_DEFINED_USER_ANNOTATION
#endif

#define LT_BO_BYTES 4096u
#define LT_MAX_BYTES (1024u * 1024u)
#define LT_MAX_BOS 64u
#define LT_FEATURE_2D 0x00000200u
#define LT_FEATURE_PE20 0x00000080u
/* Negative errno return convention. No callback may silently retry SUBMIT. */
struct lt_ops {
    void *user;
    int (*open_render)(void *,const char *);
    int (*close_fd)(void *,int);
    int (*request)(void *,int,unsigned long,void *);
    int (*map)(void *,int,uint64_t,size_t,void **);
    int (*unmap)(void *,void *,size_t);
    int (*now_ns)(void *,uint64_t *);
    int (*wait_fd)(void *,int,uint64_t);
};
struct lt_binding { uint64_t id,generation,bytes; uint32_t handle; };
struct lt_packet {
    struct le2d_record record;
    uint32_t nr_bos,nr_relocs;
    struct drm_etnaviv_gem_submit_bo bos[LT_MAX_BOS];
    struct drm_etnaviv_gem_submit_reloc relocs[LE2D_MAX_RELOCS];
};
struct lt_fixture {
    struct le2d_frame frame;
    uint8_t source[LT_BO_BYTES],initial[LT_BO_BYTES],expected[LT_BO_BYTES];
};
enum lt_state { LT_NEW=0,LT_OPEN,LT_ALLOCATED,LT_PREPARED,LT_ATTEMPTED,
    LT_INFLIGHT,LT_COMPLETED,LT_RETIRED,LT_FAILED,LT_QUARANTINED };
struct lt_bo { uint32_t handle; void *map; };
struct lt_result {
    int error,cleanup_error,pixel_match;
    enum lt_state state;
    uint32_t core,features[13],bytes_compared,crc32[2];
    uint64_t model,revision,product,customer,eco;
};
struct lt_context {
    struct lt_ops ops;
    enum lt_state state;
    int fd,fence_fd,cleanup_called;
    struct lt_bo bo[2];
};
uint32_t lt_crc32(const uint8_t *,size_t); /* diagnostic, not cryptographic identity */
int lt_fixture_make(uint32_t kind,struct lt_fixture *);
int lt_build(const struct le2d_frame *,const struct lt_binding *,size_t,struct lt_packet *);
void lt_init(struct lt_context *,const struct lt_ops *);
int lt_execute(struct lt_context *,const char *,uint32_t,uint32_t,struct lt_result *);
/* Quarantined contexts refuse cleanup/reuse. The standalone process exits;
 * kernel-owned job references persist. Exit/close is NOT GPU cancellation. */
int lt_cleanup(struct lt_context *);
const struct lt_ops *lt_linux_ops(void); /* separate DEVICE build only */
#endif
