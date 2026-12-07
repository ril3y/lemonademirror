/* SPDX-License-Identifier: MIT */
#ifndef LD_DECODED_H
#define LD_DECODED_H
#include "../csc-panel/panel.h"
#define LD_CASE 0x00070001u
#define LD_NV12 0x3231564eu
#define LD_PACKED_BYTES 3110400u
#define LD_MAX_DMABUF_BYTES (16u*1024u*1024u)
/* POD adapter boundary: offsets refer to the DMA-BUF, not GstBuffer address
 * space. No caller-supplied CLI fd, implicit colorimetry or owned fallback. */
struct ld_source {
    uint64_t generation,fd_bytes,memory_offset,memory_bytes,offset[2];
    uint64_t modifier,storage_device,storage_inode;
    uint32_t fourcc,width,height,pitch[2],plane_count,memory_count;
    uint32_t crop_x,crop_y,crop_width,crop_height;
    int fd,dmabuf,producer_complete,lease_held,explicit_colorimetry,bt601_limited;
    int progressive,square_pixels,linear_caps;
};
struct ld_producer {
    void *user;
    int (*acquire)(void *,struct ld_source *);
    /* READ-only exporter mapping, DMA_BUF START/END READ balanced internally.
     * Compact Y then interleaved UV; never initializes producer/GPU memory. */
    int (*snapshot)(void *,const struct ld_source *,uint8_t *,size_t);
    int (*release)(void *); /* normal or known-complete cleanup ONLY */
};
struct ld_read_ops { void *user;int (*sync)(void *,int,uint64_t); };
struct ld_read_result { unsigned starts,ends;int error; };
struct ld_result {
    int error,cleanup_error,producer_release_error,fence_checked,fence_status;
    int pixel_match,source_unchanged;
    enum lt_state state;
    uint32_t core,features[13],stage,submit_attempts,prime_imports,owned_allocations,target_mappings;
    uint32_t source_reads,source_crc32,target_crc32,target_mismatches,target_guard_mismatches;
    uint32_t bytes_compared,packet_words,bands;
    uint64_t model,revision,product,customer,eco;
    struct ld_source source;
};
struct ld_context {
    struct lp_context gpu;
    struct ld_producer producer;
    struct ld_source source;
    int acquired,release_called,release_error;
    uint8_t *before,*after,*expected; /* CPU arrays; never bound to GPU */
};
int ld_validate(const struct ld_source *);
int ld_same_source(const struct ld_source *,const struct ld_source *);
int ld_snapshot(const struct ld_source *,const uint8_t *,size_t,uint8_t *,size_t,const struct ld_read_ops *,struct ld_read_result *);
int ld_build(const struct ld_source *,uint32_t,uint32_t,struct lt_packet *);
int ld_reference(const uint8_t *,size_t,uint8_t *,size_t);
void ld_init(struct ld_context *,const struct lt_ops *,const struct ld_producer *,uint8_t *,uint8_t *,uint8_t *);
int ld_cleanup(struct ld_context *);
int ld_execute(struct ld_context *,struct lt_packet *,struct ld_result *);
const struct lt_ops *ld_linux_ops(void); /* separate compile-only device adapter */
#endif
