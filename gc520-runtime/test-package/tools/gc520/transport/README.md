# GC520 A1 owned-BO RAM transport prototype

**Offline review candidate. No device execution or GPU qualification.** This
separate component does not change M0's host-only CLI, GC600 GL, an image,
service, compositor profile, held Rust file, camera or display ownership.

`make check` builds/runs only the native **fake-UAPI** checker. Its executable
has no open/ioctl/mmap/poll/loader imports. The checker verifies native ELF
architecture before execution, refuses the device-runner filename, and refuses
cross-built binaries before binfmt. Neither native nor ARM device runner has
been run, including `--help`.

```sh
make check
make device                 # COMPILE ONLY; never execute as an offline check
make all device BUILD=build-arm64 CC=aarch64-linux-gnu-gcc AR=aarch64-linux-gnu-ar
```

Native ASan/UBSan: use a separate BUILD, Clang sanitizer compile/link flags, and
`ASAN_OPTIONS=detect_leaks=0 make check`. LeakSanitizer cannot operate under this
host sandbox's ptrace restriction; no leak-check claim is made.

## What is implemented

- A single fixed clear, copy or opacity255 premultiplied AR24→AR24 OVER fixture
  per process; 8×6 asymmetric images, nonzero source/destination origins,
  clipped crop, six alpha boundary values, 32-byte pitch, 64-byte plane offset.
  Two owned4KiB BOs only. No imported buffers, arbitrary packet input or loops.
- Open only an explicit `/dev/dri/renderD128..255` character node; validate its
  retained fd's DRM major/minor and exact etnaviv driver name. No card/KMS node,
  DRM master, modeset, ioctl for reset, camera, raw disk, PRIME or USERPTR.
- Discover all four core indices and require exactly one GC520 with reviewed
  identity model520/rev5341/product5202/customer0/eco0, PIPE_2D and PE2.0 set,
  no PIPE_3D/VG. Require all13 effective feature words to match the captured profile in
  `observed-profile.json`. This pins driver-reported evidence, not silicon
  correctness or the conditional customer204 database variant. Mismatch aborts before
  allocation rather than guessing or forcing feature flags.
- Re-encode validated M0 frames. Bind allocation identities/generations/sizes,
  reject aliases/stale metadata, deduplicate the wire BO table, union access,
  sort byte-offset relocations, zero presumed/softpin/unused fields. Only kernel
  relocations; `pipe` is discovered core index, `exec_state` is ETNA_PIPE_2D.
  Keep implicit sync; request one output sync_file.
- CACHED|FORCE_MMU GEM allocations, GEM_INFO mmap, CPU_PREP/FINI bracketing around
  initialization/readback, absolute monotonic PREP deadlines. SUBMIT is never
  automatically retried, including EINTR. Output fence poll has a finite
  deadline and error checks; SYNC_IOC_FILE_INFO must report success, not merely
  fd readability. Full4096-byte target AND source/guard comparison against the
  CPU oracle follows successful fence and CPU_PREP. CRC32 is diagnostic only.
- Explicit uncertainty: a submit error can occur **after queueing** in the staged
  kernel. Submit failure, invalid/missing fence, fence error, timeout or post-
  submit clock/query failure quarantines the context. No automatic cleanup,
  buffer reuse, next job, driver reset or retry follows. `lt_execute` refuses a
  second attempt and `lt_cleanup` refuses a quarantined context. The caller must
  not reinitialize/discard that context and reuse its allocations.
- A normal completed/pixel-mismatch path retires resources with checked cleanup.
  Cleanup is attempted once; cleanup errors fail the operation and are reported,
  not treated as success or blindly retried. A failed unmap can remain mapped
  until process exit; close/GEM_CLOSE errors may be ambiguous and are not retried.

This is a synchronous standalone qualification client, not an asynchronous
renderer API. Imported-storage identity, producer/acquire and consumer/release
fences, compositor leases, scanout retirement, rotation, NV12, scaling, masks
and global opacity remain outside A1. A2 handles PRIME import separately.

## What passing host tests means

Fake callbacks reconstruct the wire request and run M0's independent packet
mock against RAM; they check core selection, flags, cache brackets, sorted
relocations and resource ownership. Fault injection hits each callback boundary
in a complete successful trace. Additional cases include late queued-submit
ENOMEM/EINTR, active/error/missing fence, timeout/disconnect, bad identity/
features, duplicate handles, bad offsets, failed cleanup, altered guard bytes,
stale generations and bounded PREP retries. These are host models, not executed
Linux syscalls or a validation of the real kernel's cache/fence behavior.

`tests/fixtures.py` independently builds expected bytes and alpha equations in
Python; `check_host.py` compares its CRC values with C's fixture construction.
`fixture-identities.json` records SHA256 of the deterministic4KiB buffers.
Exact readback is intentionally strict; any silicon rounding difference is a
failed experiment to analyze, not permission to silently relax the oracle.

`tests/abi.c` compiles fixed UAPI sizes/offsets/ioctl values for native64 and
AArch64. `source-identities.json` pins the staged kernel and M0 inputs. The raw
kernel UAPI is retained byte-for-byte; the local include erases only the
`__user` annotation, as installed userspace headers do. Source annotations and
per-file license notices remain present; see `vendor/README.md`.

Target evidence says6.18.60-dirty and libdrm2.4.124-2, but matching version text
**does not prove** the target's dirty driver equals our staged source. This
runner does not link libdrm. Target loader/driver compatibility remains a review
and device-session gate; cross-link success alone does not close it.

## Proposed B, never run here

See [proposed-B.md](proposed-B.md). A1 must be independently reviewed first and
Claude must obtain the separate user-watched/tone-first session. RAM-only work
can hang/reset shared graphics. Poll deadlines and an outer timeout cannot
preempt every kernel ioctl, cancel a queued job or guarantee recovery. Closing
fds/process exit releases OS refs but **does not cancel** a GPU job; kernel job
refs must retain allocations. An error/timeout means stop, preserve logs and
review, not automatically run the next case or restart the service.

## Live identity correction before the first submit

The watched metadata-only preflight reported customer0 and a coherent set of
13 effective words that differs from the original customer0x204 hwdb candidate.
The earlier executable correctly aborted this variant before allocation. This
revision accepts only the exact observed identity/vector; it rejects0x204 and
every one-bit mutation of the13 captured words before any GEM allocation.
Command packets, fixture bytes, relocation/cache/fence policy and no-retry
quarantine behavior are unchanged. No device executable has run on our side.
A new binary/hash and review are required; do not patch an executable or loosen
its checks on-device. The capture does not qualify rotation, CSC or any new op.

## COPY qualification increment

[The owned-BO COPY protocol](COPY.md) adds focused host tests and a one-shot
watched proposal. COPY itself was already present at2b2a10c: production sources,
packets, live profile, cache/fence and cleanup behavior are unchanged by that
increment. A fresh rebuilt ELF identity belongs to the isolated handoff; host
success or rebuilt bytes do not authorize execution or qualify COPY on silicon.

## AR24 OVER qualification increment

[The alpha-over protocol](ALPHA-OVER.md) adds independent pixel anchors and
blend-state checks for the already-present opacity255 premultiplied AR24 path.
It changes no production code and qualifies no hardware until the separately
reviewed watched experiment passes. Global opacity/masks/XR24 and all other
unsupported families remain declined.

## Failed OVER diagnostic proposal

[The diagnostic protocol](DIAGNOSTIC-OVER.md) records the observed OVER mismatch
and a bounded post-fence snapshot proposal. It adds no blend fix, new packet,
feature override or relaxed oracle. Collection needs a new reviewed executable
and new watched submission; the old normally-cleaned BOs cannot be recovered
by a read-only query after process exit. Alpha remains unqualified.
# Independent OVER arithmetic matrix (offline proposal)

`--case over-matrix` selects diagnostic ID0x10003, not a new M0 operation.
It uses ONE existing premultiplied AR24 OVER op, same two4KiB owned BOs,
offset64/stride32,8x96 pixels, all256sourcealphas against dstalpha86/254/255.
The portable round255 oracle and legacy cases are unchanged. This case is
for independently testing candidate numerical models against captured bytes;
an exact fit of the earlier12pixel calibration does not choose a unique rule.
See MATRIX.md. New device binary requires separate review and watched approval.

## First fixed non-square rotation proposal

`rotate-ccw-owned` is a new experimental case262145, not a generic capability.
It assembles ONE source-mapped8x16->16x8 owned AR24 job with full crop/origin0,
opacity255/no blend, fixed pitches/64byte offsets, no imports/CSC/scale/scanout.
The global M0 encoder and host-only rotation/ stub remain declined. Only the
transport's separate fixed-frame checker accepts this exact new geometry.
See ROTATION-OWNED.md and rotation/owned-static-contract.json. Its source-backed
CCW prediction still requires independent review and a watched hardware test;
passing host mocks does not establish direction, pixels or performance on GPU.
No deployment, profile change or compositor/image integration is implied.
