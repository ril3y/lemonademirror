/* SPDX-License-Identifier: MIT */
#ifndef LS_STREAM_H
#define LS_STREAM_H
#include "../decoded/decoded.h"
#include "corpus.h"
#define LS_CASE 0x00070002u
struct ls_record {
    uint32_t index,metadata_width,metadata_height;
    uint64_t pts,generation;
    char source_sha[65];
    struct ld_result result; /* one independent qualified GPU transport context */
};
struct ls_ops {
    void *user;
    int (*frame)(void *,uint32_t,struct ls_record *);
    int (*finish)(void *,int); /* true iff all input frames verified */
    int (*now)(void *,uint64_t *);
};
struct ls_result {
    enum lt_state state;
    int error,cleanup_error,finish_called,used;
    uint32_t attempted,verified,reused,unique_storage;
    uint64_t bytes_compared,started_ns,finished_ns;
    struct ls_record frames[LS_COUNT];
};
int ls_record_validate(const struct ls_record *,uint32_t);
int ls_run(const struct ls_ops *,struct ls_result *);
#endif
