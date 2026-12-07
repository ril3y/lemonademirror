/* SPDX-License-Identifier: MIT */
#ifndef LP_PANEL_H
#define LP_PANEL_H
#include "le2d_transport.h"
#define LP_CASE 0x00060002u
#define LP_WIDTH 1080u
#define LP_HEIGHT 1920u
#define LP_SOURCE_PITCH 1088u
#define LP_Y_OFF 256u
#define LP_UV_OFF 2093056u
#define LP_SOURCE_END 3137536u
#define LP_SOURCE_ACTIVE_BYTES 3110400u
#define LP_IMAGE_BYTES 8294400u
#define LP_BO_BYTES 8298496u
#define LP_WORDS 1774u
#define LP_BANDS 120u
#define LP_SAMPLES 32u
#define LP_JSON_BYTES 8192u
struct lp_sample { uint32_t offset; uint8_t expected,actual; };
struct lp_view {
    uint32_t bytes,crc32,mismatches,guard_mismatches,sample_count;
    int match,fini_error;
    struct lp_sample samples[LP_SAMPLES];
};
struct lp_result {
    int error,cleanup_error,fence_checked,fence_status,pixel_match;
    enum lt_state state;
    uint32_t core,features[13],bytes_compared,submit_attempts,stage,allocated_bos,mapped_bos,packet_words,bands;
    uint64_t model,revision,product,customer,eco;
    struct lp_view view[2]; /* target, source; no giant snapshots */
};
struct lp_context {
    struct lt_ops ops;
    enum lt_state state;
    int fd,fence_fd,cleanup_called;
    struct lt_bo bo[2]; /* Owned cached BOs only; fixed LP_BO_BYTES mapping. */
};
struct lp_job { struct le2d_frame frame; struct lt_packet packet; };
uint8_t lp_byte(unsigned role,uint32_t offset); /* 0 expected target,1 source,2 initial target */
int lp_guard(unsigned role,uint32_t offset);
void lp_frame(struct le2d_frame *);
int lp_build(const struct le2d_frame *,const struct lt_binding *,size_t,struct lt_packet *);
void lp_init(struct lp_context *,const struct lt_ops *);
int lp_cleanup(struct lp_context *);
int lp_execute(struct lp_context *,const char *,uint32_t,struct lp_job *,struct lp_result *);
int lp_json(char *,size_t,const struct lp_result *);
const struct lt_ops *lp_linux_ops(void); /* separate DEVICE build only */
#endif
