/* SPDX-License-Identifier: MIT */
#ifndef LUMENOS_ETNA2D_H
#define LUMENOS_ETNA2D_H
#include <stddef.h>
#include <stdint.h>

/* Host-only semantic/recording ABI. NO device transport or GPU entrypoint. */
#define LE2D_ABI 1u
#define LE2D_MAX_OPS 32u
#define LE2D_MAX_WORDS 4096u
#define LE2D_MAX_RELOCS 64u
#define LE2D_MAX_DIM 4096u
#define LE2D_MAX_STORAGE (128u * 1024u * 1024u)
enum le2d_status { LE2D_OK, LE2D_INVALID, LE2D_UNSUPPORTED, LE2D_CAPACITY, LE2D_ALIAS };
enum le2d_format { LE2D_XR24 = 1, LE2D_AR24, LE2D_NV12 };
enum le2d_kind { LE2D_CLEAR = 1, LE2D_COPY, LE2D_OVER, LE2D_ROTATE, LE2D_CSC, LE2D_SCALE };
enum le2d_color { LE2D_RGB = 0, LE2D_BT601_LIMITED, LE2D_BT709_LIMITED };
enum le2d_access { LE2D_READ = 1, LE2D_WRITE = 2 };

struct le2d_plane {
    uint64_t storage_id, generation, bytes, offset;
    uint32_t stride;
};
struct le2d_image {
    uint32_t format, width, height, plane_count;
    uint64_t modifier; /* only LINEAR=0 in this revision */
    struct le2d_plane planes[2];
};
struct le2d_rect { uint32_t x, y, w, h; }; /* half-open, no negative coordinates */
struct le2d_op {
    uint32_t kind;
    struct le2d_image source;
    struct le2d_rect src, dst, clip;
    uint32_t argb, rotation, opacity, color;
};
struct le2d_frame {
    uint32_t abi, op_count;
    uint64_t frame_id, scene_generation;
    struct le2d_image target;
    struct le2d_op ops[LE2D_MAX_OPS];
};
struct le2d_reloc {
    uint32_t word_index, access;
    uint64_t storage_id, generation, offset;
};
struct le2d_record {
    uint32_t abi, word_count, reloc_count;
    uint64_t frame_id, scene_generation;
    uint32_t words[LE2D_MAX_WORDS];
    struct le2d_reloc relocs[LE2D_MAX_RELOCS];
};
struct le2d_decline { uint32_t op_index; enum le2d_status status; };

/* Validate the WHOLE frame. Unsupported families decline before any encoding.
 * Current recorder: LINEAR RGB clear + same-format unscaled copy, plus the
 * source-mapped premultiplied AR24->AR24 OVER tuple at opacity255 only.
 * OVER requires premultiplied source AND target pixels as a caller contract;
 * descriptors cannot inspect a future GPU allocation to establish that.
 * This records experimental packets; it does not qualify them on GC520. */
enum le2d_status le2d_validate(const struct le2d_frame *, struct le2d_decline *);
enum le2d_status le2d_encode(const struct le2d_frame *, struct le2d_record *, struct le2d_decline *);
const char *le2d_status_name(enum le2d_status);

/* CPU reference surface: pointers address the START of each backing storage,
 * not its plane offset. Shared-plane storage uses identical pointers/sizes.
 * Software reference execution is explicitly NOT a hardware fallback. */
struct le2d_ram { uint8_t *storage[2]; size_t bytes[2]; };
enum le2d_status le2d_reference(const struct le2d_image *target, struct le2d_ram target_ram,
                               const struct le2d_op *op, struct le2d_ram source_ram);
#endif
