# Bounded full-size fused timing prototype

Execution prerequisite: the exact full-size correctness case393218 must have
passed with verified capture, process exit, clean kernel delta and healthy
originalUI. CPU/fake success alone never satisfies this gate. The verified
capture is bbe7042d063d733a97d31064e4bdb6d5b5e731030f50562e6dc87a9cc4ddf860;
operator report030505-ebcada2c supplies exit0/clean kernel/UI.

This NEW benchmark plans17successful submissions,1warmup+16measured,oneinflight.
They are NOT retries or a hidden extension of the one-job correctness test.
Same qualified1774word/120bandNV12601+CCW packet rebuilt only after previous
knownfence1 and previousfence-fd retirement. Same source/target8298496B BOs,
sourceY256/UV2093056/pitches1088/physical1080x1920,target+64/pitch7680/1920x1080.
No CPUaccess/reinitialization between jobs,source fixed and buffers reused.
OnlyFINAL source+target full16596992B comparisons run afterjob17; intermediate
pixels aren'tchecked. No VPU/foreignproducer/import/overlay/scanout/framepacing.

CLOCK_MONOTONIC timestamps beforeSUBMIT,afterioctlreturn andafterknownfence/
status record HOST wall submit-to-known-completion. Completioninterval includes
fence retirement,packetrebuild andhost scheduling. These aren't hardwareGPU
cycles/timestamps; the ioctlmayblock, so500ms is subsequentfencewait,not a
completejobdeadline. Sixsecond seriesbudget plus12s outerwatchdog cannot
prove blockedkernelwork cancellation. Init/readback excluded fromsamples.
All17orderedrawsamples retained; min/mean/max use1..16. Syntheticfake clocks
are labeledfake and never treated as device timing.

Any errorSTOPS whole sequence: no retry/resume/reset/fallback. Beforeknown
completion, submit/wait/status/clockuncertainty quarantinesBOTHleases, no later
job/readback/reuse/teardown. Afterknowncompletion, timestamp/retirement/budget/
readback/cleanup failure stops and may cleanup safely. Partialseries neverPASS.
Correctness-source profiles/heapcache/lifetimepolicy unchanged. Timingloop is
source-identical to previously reviewed RGBtiming after one diagnostic guard
predicate normalization for NV12padding/tail. Existingcorrectness files intact.

Defaultbuild/check runs only guardednativefake; ARMdevice compiled/staticreview
ONLY. FixedCLI nv12-601-ccw-panel-timing,500ms,17jobs,6sseriesbudget; arbitrary
parameters refused. Exactmanifest cleanenv/stagedSHA/context/profile/owner+
kernelbaseline and establishedwatched/tonefirstprotocol apply BEFORE anyjob.
RAMcanfaultsharedgraphics. No target action/staging/permission byCodex.

A validtimingreport requires all17knowncompletions+17samples,exactfinalbytes/
CRCs/cleanup/profile,clean kernel/UI. Observed16.666667ms budget booleans are
DATA: a slowvalidrun is not a transportfailure. Fastvalues indicate component
headroom only: serialsamebuffers/fixedcontent/shortburst/hotcache do not prove
coldproducer performance,intermediateframecorrectness,sustainedthermal60fps,
GPUhardwaretime,presentation or combinedUI/video/physicalscanout. Global
scanoutfalse/gpu_qualifiedfalse and defaultGC600 gates remain unchanged.
