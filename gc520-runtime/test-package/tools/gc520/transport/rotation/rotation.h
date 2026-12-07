/* SPDX-License-Identifier: MIT */
#ifndef LR_ROTATION_H
#define LR_ROTATION_H
#include "lumenos_etna2d.h"
/* CPU-only geometry. These are mathematical directions in top-left image
 * coordinates, NOT Vivante angle encodings or Weston transform names. */
#define LR_CLOCKWISE 90u
#define LR_COUNTERCLOCKWISE 270u
struct lr_plan {
    struct le2d_rect rotated_crop_bounds; /* crop in full rotated source */
    struct le2d_rect writes; /* intersection(dst, clip) in target coordinates */
    uint32_t source_rotated_width, source_rotated_height;
};
enum le2d_status lr_plan_frame(const struct le2d_frame *, struct lr_plan *);
/* CPU oracle only; NO software fallback or production rendering entrypoint.
 * Storage pointers address allocation start, sizes must equal descriptors. */
enum le2d_status lr_reference(const struct le2d_frame *, const uint8_t *, size_t,
                              uint8_t *, size_t);
/* Always declines valid rotation; clears record before returning. No packets. */
enum le2d_status lr_encode_disabled(const struct le2d_frame *, struct le2d_record *);
#endif
