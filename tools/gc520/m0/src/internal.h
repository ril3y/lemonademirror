/* SPDX-License-Identifier: MIT */
#ifndef LE2D_INTERNAL_H
#define LE2D_INTERNAL_H
#include "lumenos_etna2d.h"
enum le2d_status le2d_image_check(const struct le2d_image *);
enum le2d_status le2d_op_check(const struct le2d_image *, const struct le2d_op *);
#endif
