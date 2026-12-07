# GC520 M0: host-only recording and CPU reference foundation

This isolated component has **no device transport**. It opens no DRM/render node,
imports no DMA-BUF, submits no GPU command and cannot take over a display. There
is no hidden `--device` or `--submit` option. It is not enabled by image build,
systemd, a renderer profile or any managed player.

## Delivered scope

| Family | Semantic CPU reference | Experimental packet recorder | GC520 execution |
|---|---|---|---|
| Clear / same-format RGB copy | Implemented | Implemented | Not performed or qualified |
| Premultiplied AR24 source-over AR24, opacity255 | Implemented | Source-mapped experimental tuple | Not performed or qualified |
| Global opacity / masks / OVER into XR24 | Reference opacity only | Explicitly unsupported | Not performed |
| RGB 0/90/180/270 clockwise rotation | Implemented | Explicitly unsupported | Not performed |
| LINEAR NV12 → RGB, limited-range601/709 | Implemented | Explicitly unsupported | Not performed |
| Nearest-neighbor RGB scaling | Implemented | Explicitly unsupported | Not performed |
| CSC → RGB rotate → scale → alpha chain | CPU-only sequence | No fused encoding | Not performed |

The staged command words are a **draft for review**, not a tested GC520 program.
The independent mock decoder checks recording semantics against RAM reference
outputs; it cannot establish silicon behavior, cache ordering, fence correctness,
fault handling or performance. In particular its X-byte handling is a chosen
reference convention, not proof of how hardware stores XR24's unused byte.

Other alpha tuples and rotation/CSC/scaling register sequences remain fail-closed
rather than guessing their PE2.0 combination rules from a generic capability bit. This is
the M0 host foundation, not completion of every later M0 hardware phase. No
`rea` tool was available in the authoring environment; no rea run is claimed.

## Build and check on the development host

```sh
make check
```

No library beyond the C runtime is linked. `tests/check_host.py` verifies the
ELF architecture **before** execution, audits unexpected device/transport imports,
runs the CPU suite, and checks that device/submit CLI modes do not exist. This
prevents a cross-built executable from being automatically launched via binfmt.

Cross-compile only (do not run):

```sh
make all BUILD=build-arm64 CC=aarch64-linux-gnu-gcc AR=aarch64-linux-gnu-ar
```

Both builds compile descriptor size/offset assertions in `tests/abi.c`. They are
in-process C ABI checks, not a portable IPC format or proof of target linkage.
The AArch64 artifacts must stay unexecuted until a separately authorized session.
There is no install target or root requirement.

For native address/undefined-behavior checking, build in another directory with
Clang `-fsanitize=address,undefined` in compile/link flags and run `make check`.
If LeakSanitizer cannot run under the host sandbox's ptrace restriction, record
that limitation and use `ASAN_OPTIONS=detect_leaks=0`; do not claim a leak check.
This library itself performs no heap allocation.

## API and input contract

`include/lumenos_etna2d.h` defines versioned immutable frame descriptors, typed
images/planes, per-storage IDs and generations, half-open rectangles, and
symbolic read/write relocations. Each plane describes its own storage/extent;
NV12 planes can refer to one storage or separate storages. No integer FD value,
GPU VA, physical address or pointer is accepted by the encoder. CPU-reference
RAM pointers live in a separate API and are never encoded.

The caller owns immutable descriptors for the duration of a synchronous call.
Validation checks **every** operation before recording any packet. An unsupported
topmost surface leaves the record empty. Unknown ABI, format, modifier, operation,
color interpretation, dimensions, clipping, overflow, alias, offset or alignment
fails rather than silently choosing a conversion or fallback. Initial recording
requires LINEAR RGB,32-byte pitch alignment and64-byte plane offsets; these are
conservative prototype restrictions, not measured maxima for every GC520 path.

A repeated storage ID+generation must declare one consistent allocation size
throughout a frame; different image views may still have different offsets and
pitches. This is descriptor coherence, not proof that a future imported FD maps
to the claimed storage. The real importer must validate actual BO identity and
extent independently.

The record has bounded words/relocations and zero address placeholders. Storage
ID + generation and offset remain symbolic. Destination relocations carry
READ|WRITE; source relocations READ. A future adapter must resolve owned BOs,
union per-BO access flags, validate actual layouts and retain leases. These
records are **not** `drm_etnaviv_gem_submit` structs and cannot be passed directly
to an ioctl. Kernel pipe selection, fences, deadlines and retirement are absent.
Do not invent userspace END/LINK/interrupt packets to make them executable.

The CPU reference uses byte-defined little-endian ARGB/XRGB storage, standard
premultiplied source-over with nearest integer division by255, and explicit
global opacity. It checks premultiplication before modifying a target. RGB
rotation uses clockwise geometric mappings; scale is top-left-aligned nearest
neighbor, not a promise of hardware filter quality. The601/709 limited-range
oracle uses documented Q8 coefficient approximations and rounding in
`src/reference.c`; future hardware comparison needs an explicit color/rounding
tolerance. Full range, HDR, custom CSC and NV12 combined scaling are unsupported.

RAM operations honor visible crop, clip, pitches and plane offsets. Both named
storage aliasing and overlapping RAM source/target ranges are rejected. Guards,
padding and untouched pixels are compared in the clear/copy mock tests. The
mock decoder first validates the complete record before modifying mock RAM.
Its restricted clear/copy/AR24-over contract rejects relative/tiled/rotated/mirrored
or different-format packet state, unsupported ROP/alpha state, malformed strides,
insufficient target access, ambiguous bindings, overlapping RAM and a missing
PE2D-flush record. These are checks on the draft format, not a proof of actual
cache completion or GPU fences. The original mock omitted several such state
checks; regression mutations now establish that it cannot silently interpret
those unsupported packets as absolute RGB copies.

## Source-mapped premultiplied OVER tuple

Pinned xf86-video-armada `f6e3128e762f6541d3168fff166dc13c01ddbe58`
provides the missing XRender premultiplied `PictOpOver` path. Its operation table
selects source ONE / destination INVERSED; `etnaviv_set_blend` emits
ALPHA_CONTROL=`1`, ALPHA_MODES=`0x31000000`, global colors zero and all PE2.0
color-multiply modes disabled. M0 adds exactly that blend state to its existing
absolute-coordinate BIT_BLT recorder. The old attic straight-alpha example's
`0x32110000` mode and premultiply bits are deliberately not reused.

The new experimental tuple requires LINEAR AR24 source and AR24 target,
identity-size geometry, RGB interpretation, opacity255, no mask and no rotation.
Crop and clip may differ. Both surfaces must contain premultiplied pixels; this
is a caller contract, because descriptors cannot establish the contents of a
future GPU allocation. The CPU reference checks that semantic precondition.
The packet mock uses an independent rounded-/255 calculation and compares RAM,
padding and guards. Source over translucent targets and alpha boundaries are
covered, along with repeated overlaps and clear/copy state transitions.
The precise silicon rounding and the existing geometry still need RAM readback
on GC520rev5341; matching two host models does not establish them.

`armada-alpha-source.json` pins the inspected source and records the equation
and selected words. `tests/armada_constants.c` independently checks those words
against the pinned submodule's real generated header (syntax only):

```sh
cc -std=c11 -fsyntax-only -I"$ARMADA/etna_viv/src" tests/armada_constants.c
aarch64-linux-gnu-gcc -std=c11 -fsyntax-only -I"$ARMADA/etna_viv/src" tests/armada_constants.c
```

The external source is review evidence, not a build dependency or runtime
permission. No Xorg/galcore implementation is linked or vendored. AR24-only
avoids importing the driver's non-alpha destination fixups. No claim is made
that its display-plane Xv path supplies GC520 NV12 CSC. The source distinction
and unsupported combinations remain visible in the capability response.

## Compositor boundary and the next phases

This is the pure validation/recording portion of the ACCEL-BACKEND proposal in
`docs/lumenos-gc520-enablement.md` and `docs/lumenos-compositor-design.md`.
It does **not** implement live `probe`, import/`prepare_frame`, asynchronous
`compose` or `retire`. Adding those is a separately reviewed change. The shell
continues owning layout, z-order, hit regions and damage; GC600 GL stays default.

Before enabling another packet family, obtain pinned source/trace evidence for
its actual state semantics, add independent decode/oracle tests, and keep its
GC520 execution qualification distinct. Sequence: clear/copy → alpha → RGB
rotation → NV12 CSC → scale → combinations. The feature database is a hypothesis
input, not permission to promote all combinations at once.

Before ANY future GPU transport exists: verify full live identity/effective
features; review BO imports/relocations, fences and producer/consumer lifetime;
handle the kernel's potentially queued-job-on-error case; enforce finite job
deadlines and quarantined outputs; prohibit modeset/DRM master in a RAM-only
client; and obtain the separate user-watched/tone-first test authorization.
No target query, GPU workload, on-glass test, image or held Rust change is
authorized by this host-only component or its successful mock checks.
