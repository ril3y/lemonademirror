/* SPDX-License-Identifier: MIT */
#ifndef LE2D_MOCK_H
#define LE2D_MOCK_H
#include "lumenos_etna2d.h"
struct mock_storage {uint64_t id,generation;uint8_t *data;size_t size;};
int mock_execute(const struct le2d_record *,struct mock_storage *,size_t);
int host_suite(void);
#endif
