/* SPDX-License-Identifier: MIT */
/* Syntax-only source cross-check. Requires the pinned external Armada header;
 * never linked into the library/CLI and contains no executable code. */
#include <stdint.h>
#include <etnaviv/state_2d.xml.h>
_Static_assert(VIVS_DE_ALPHA_CONTROL == 0x127cu, "alpha control address");
_Static_assert(VIVS_DE_ALPHA_MODES == 0x1280u, "alpha modes address");
_Static_assert(VIVS_DE_GLOBAL_SRC_COLOR == 0x12c8u, "source global address");
_Static_assert(VIVS_DE_GLOBAL_DEST_COLOR == 0x12ccu, "destination global address");
_Static_assert(VIVS_DE_COLOR_MULTIPLY_MODES == 0x12d0u, "multiply address");
_Static_assert((VIVS_DE_ALPHA_CONTROL_ENABLE_ON |
    VIVS_DE_ALPHA_CONTROL_PE10_GLOBAL_SRC_ALPHA(0u) |
    VIVS_DE_ALPHA_CONTROL_PE10_GLOBAL_DST_ALPHA(0u)) == 1u, "enable only");
_Static_assert((VIVS_DE_ALPHA_MODES_SRC_BLENDING_MODE(DE_BLENDMODE_ONE) |
    VIVS_DE_ALPHA_MODES_DST_BLENDING_MODE(DE_BLENDMODE_INVERSED)) == 0x31000000u,
    "PictOpOver ONE/INVERSED");
_Static_assert((VIVS_DE_COLOR_MULTIPLY_MODES_SRC_PREMULTIPLY_DISABLE |
    VIVS_DE_COLOR_MULTIPLY_MODES_DST_PREMULTIPLY_DISABLE |
    VIVS_DE_COLOR_MULTIPLY_MODES_SRC_GLOBAL_PREMULTIPLY_DISABLE |
    VIVS_DE_COLOR_MULTIPLY_MODES_DST_DEMULTIPLY_DISABLE) == 0u,
    "already premultiplied, no multiplication or demultiplication");
_Static_assert((VIVS_DE_ALPHA_MODES_SRC_ALPHA_MODE_NORMAL |
    VIVS_DE_ALPHA_MODES_DST_ALPHA_MODE_NORMAL |
    VIVS_DE_ALPHA_MODES_GLOBAL_SRC_ALPHA_MODE_NORMAL |
    VIVS_DE_ALPHA_MODES_GLOBAL_DST_ALPHA_MODE_NORMAL |
    VIVS_DE_ALPHA_MODES_PE10_SRC_COLOR_MULTIPLY_DISABLE |
    VIVS_DE_ALPHA_MODES_PE10_DST_COLOR_MULTIPLY_DISABLE |
    VIVS_DE_ALPHA_MODES_SRC_ALPHA_FACTOR_DISABLE |
    VIVS_DE_ALPHA_MODES_DST_ALPHA_FACTOR_DISABLE) == 0u,
    "all extra alpha factors disabled");
