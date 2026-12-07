/* SPDX-License-Identifier: MIT */
#ifndef LP_TIMING_H
#define LP_TIMING_H
#include "panel.h"
#define LP_TIMING_CASE 0x00060003u
#define LP_TIMING_JOBS 17u
#define LP_TIMING_MEASURED 16u
#define LP_TIMING_JSON_BYTES 16384u
struct lp_timing_sample { uint64_t start_ns,return_ns,completion_ns,latency_ns,interval_ns; };
struct lp_timing_result {
    struct lp_result base;
    uint32_t completed_jobs,recorded_jobs;
    struct lp_timing_sample samples[LP_TIMING_JOBS];
};
int lp_timing_execute(struct lp_context *,const char *,uint32_t,struct lp_job *,struct lp_timing_result *);
int lp_timing_json(char *,size_t,const struct lp_timing_result *);
#endif
