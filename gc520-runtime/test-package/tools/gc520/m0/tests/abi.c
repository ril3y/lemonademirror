/* SPDX-License-Identifier: MIT */
#include "lumenos_etna2d.h"
#include <stddef.h>
/* Compile on native x86_64 and AArch64; never execute the AArch64 result.
 * These are in-process descriptor shapes, NOT an IPC serialization format. */
_Static_assert(sizeof(struct le2d_plane)==40,"plane ABI");
_Static_assert(sizeof(struct le2d_image)==104,"image ABI");
_Static_assert(sizeof(struct le2d_op)==176,"operation ABI");
_Static_assert(sizeof(struct le2d_frame)==5760,"frame ABI");
_Static_assert(sizeof(struct le2d_reloc)==32,"symbolic relocation ABI");
_Static_assert(offsetof(struct le2d_reloc,storage_id)==8,"relocation alignment");
_Static_assert(sizeof(struct le2d_record)==18464,"record ABI");
