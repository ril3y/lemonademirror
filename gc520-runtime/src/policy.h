/* SPDX-License-Identifier: MIT */
#ifndef GP_POLICY_H
#define GP_POLICY_H
#include <stdint.h>
#include <stddef.h>
struct gp_session {uint32_t uid,pid;uint64_t start_ticks;};
int gp_parse_session(const char *,size_t,struct gp_session *);
int gp_parse_proc_start(const char *,size_t,uint64_t *);
int gp_authorization(struct gp_session *);
int gp_peer_generation(const struct gp_session *);
int gp_open_input(const char *);
#endif
