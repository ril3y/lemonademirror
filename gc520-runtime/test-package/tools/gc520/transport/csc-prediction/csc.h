/* SPDX-License-Identifier: MIT */
#ifndef LC_CSC_H
#define LC_CSC_H
#include "le2d_transport.h"
#define LC_CASE 0x00050003u
#define LC_WORDS 104u
int lc_fixture(struct lt_fixture *);
int lc_build(const struct le2d_frame *,const struct lt_binding *,size_t,struct lt_packet *);
int lc_cleanup(struct lt_context *);
int lc_execute(struct lt_context *,const char *,uint32_t,struct lt_result *);
const struct lt_ops *lc_linux_ops(void);
#endif
