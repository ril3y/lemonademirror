# Clamped CSC boundary prediction (case327684)

New isolated client, no hardware packet/runtime change. Previous raw-code
PRIMARY prediction FAILED; its pre-capture clampBoth alternative exactly
matched4096target bytes (SHAfc96a11d...,CRC1926754958). This independent
predictive evidence supports inputclamping; it does not retroactively turn
that primary operation into a PASS. All earlier clients/references remain.

This new PRIMARY uses Y clamped16..235,U/V clamped16..240 BEFORE subtracting
16/128. C=limitedY-16,D=limitedU-128,E=limitedV-128. Output floor+clip0..255:
R=(298C+410E+128)//256; G=(298C-101D-209E+128)//256;
B=(298C+519D+128)//256; A255.
Only this newclient computes the candidate expectation. GenericM0 standard601
and all prior failed comparisons stay unchanged. GPU registers/coefficients/
features are NOT modified to fit it.

Same32x8 twoowned4KiB BOs,Y+256/UV+1024/strides64,target+64/pitch128;
SAME104word packet/3sorted kernelrelocs188/196/204. lc_build and execute/Linux/
golden source match prior; reused ARM runtime.text matches. Exact customer0+
13features,sourceREAD,targetREAD|WRITE,presumed0,implicit sync,cache epochs,
finite fence/status1,quarantine/cleanup/snapshots unchanged. No import/decode/
camera/rotation/scale/blend/KMS/seat/service code or global readiness change.

Fixture64chroma cells:
-28U-axis,V128 then28V-axis,U128: codes0..15,241..250,254,255.
-4Y per axis cell cycle all0..15,236..255 plus16/17/64/128/234/235.
-8anchors deliberately distinguish rounding and include legal clamp endpoints.
B atY92/U129/V128 is90 withbias128 vs91 with129; G atY58/U129/V128 is48vs49.
NeutralY80 is75 with128 vs74 with127. These source inputs/predictions are
frozen BEFORE any newcapture. Odd/even pixel positions are sampled, not odd
crop origins or different geometry. All256triplets distinct;249positions new,
7shared anchors versus prior observedfixtures.28nominal/228out-of-nominal.
This is dense boundary coverage, not exhaustive allYUV combinations.

SourceCRC1013582537,SHA
b29b503a46dc5e7fbc99d90503a31b5c1eb02c29a619f114afb7000c691a3a46.
TargetCRC3441560614,SHA
2594f441031fe6078d211e2883fe414dbca4250582bf35bd18fdb79b9e2bd915.
All4096B source+target bytes/guards frozen. No tolerance/alternate acceptance.
Bias127/129 and incomplete/no-input-clamp predictions are diagnostic only.
Independent source-from-prose reconstruction agrees on everybyte/hash/CRC;
bias127differs5bytes,bias129six. Raw/clampY-only/clampUV-only differ213/224/194.
A full match validates this bounded predictive model on new input, not unique
internal hardware arithmetic, arbitrary layouts or full-frame performance.

One job,500ms subsequent fence bound+successful SYNCstatus1,12s watchdog.
Pre-known-completion uncertainty quarantines BOTH leases, no retry/readback/
reuse/explicit teardown/reset. Known wrongpixels state8/-74 preserves both
snapshots before cleanup. Watchdog/exit is not GPU cancellation. Exactmanifest
cleanenv/profile/currentcontext+kernel/owner baseline and watched/tone-first
protocol apply; originalUI should remain healthy. No device execution in
make/check or ARMhelp/binfmt. No authorization conveyed by artifact availability.

387native+387ASan/UBSan fake assertions,35ARMUAPI assertions,10saved-checker
methods,3pre-execution guard refusals PASS. LSan disabled under sandboxptrace.
C/Python fullfixture/packet parity, prior-source/runtime reuse and fullpatch
application checks PASS. Fake arithmetic is specification consistency, not
hardware proof. Global gpu_qualifiedfalse/scanoutfalse remain even if this
limited prediction passes. Full-size/fusedrotation/import/producer lifetime/
scanout/sustained60fps remain separate gates. GC600 stays default.
