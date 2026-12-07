# GC520 diagnostic image receipts — proposed integration contract

**PLAN ONLY.** No build hook, lock, receipt parser, service, device command, or
image/profile selection is implemented by this document. The current generic
image remains unchanged. This expands the staged plan in
[the upstream evidence note](lumenos-gc520-upstream.md), following accepted
evidence package `e895b50` and lemonshatter notice `9873ae0`.

The component proposed here is an optional **RAM diagnostic**, not a renderer.
GC600 GL/default readiness remains unchanged. Foreign import remains unproven:
the actor reports A2b1's unqueued Hantro CAPTURE allocation blocked with
`EOPNOTSUPP (-95)`. An allocation prerequisite failure is neither a successful
foreign import nor evidence that all possible foreign exporters fail.

## 1. Reuse the existing manifest chain

The current image already has canonical component and release records. Extend
those records only after the transport owner freezes a reviewed diagnostic
source/binary/protocol contract:

| Existing location | Proposed addition | Required check |
| --- | --- | --- |
| `build/locks/` | Future reviewed `gc520.json` producer/input policy | Approved source inputs and scope come from the externally pinned release, not candidate strings |
| Versioned image prefix | `/opt/lumenos/gc520/<id>/` payload plus `component.json` | Exact installed files, owner/mode/ELF facts, license and input hashes |
| Image output | `gc520-component.json` | Same parsed receipt as installed `component.json`; canonical serialized bytes |
| `build-components.json` | Proposed top-level `gc520` field | Same receipt; staged file records include payload and installed receipt |
| `artifact-manifest.json` | Required GC520 receipt for an explicitly enabled diagnostic build | Exact artifact bytes/hash; absence cannot be repaired by copying a new lock |
| Release `source/` | Explicit approved producer/input sources, lock and licenses | No broad copy of captures, build trees, vendor blobs or disassembly |
| `release-manifest.json` and SHA manifests | All new release file hashes | Existing external release pin covers the entire assembled bundle |

The field is proposed as top-level `gc520`, matching the current top-level
`mesa`, `web` and `dim` convention; there is no existing nested
`components.gc520` API to assume. Existing `rootfs-layout.json` still binds the
expanded generic rootfs. Per-unit mutation requires a new final digest.

The dependency order is source/input policy -> compiled artifact -> installed
receipt -> build components -> artifact inventory -> release manifest -> the
externally distributed release pin. Avoid digest cycles: the component file
inventory excludes `component.json` itself; the outer image file inventory
hashes that installed receipt. Do not put the rootfs/release digest back inside
the receipt embedded in that rootfs. Existing release-manifest/SHA conventions
remain canonical rather than introducing a second signing or install system.

## 2. Proposed lock and receipt fields

These are field requirements for a future schema review, **not a valid lock or
sample with invented hashes**. Unknown required data blocks publication of the
enabled diagnostic component; it is not replaced with zeros or guessed values.

| Group | Required fields and meaning |
| --- | --- |
| Identity | Schema version, component ID, `kind=ram-diagnostic`, versioned prefix, `state=installed-offline-checked` |
| Producer | Frozen source revision, explicit source/patch/input manifest digest, build recipe digest, source epoch, canonical compiler/flags/linker identities |
| Build kernel | Kernel build/check receipt digests, kernelrelease, exact UAPI/header input digests and target ABI; this is a compile contract, not live-kernel proof |
| Payload | Exact file paths, sizes, SHA256s, modes and intended owners; ELF machine/class/endian, interpreter and dependency facts when dynamically linked |
| Protocol | Version and digest of the owner's case/result-schema registry; exact recognized cases and their argument/result semantics |
| Evidence | Public synthetic vector/model package digest; narrow scope IDs; references/digests for frozen actor attestations and artifact identities where reviewed |
| Licensing | Exact licensed source/license-file inventory and required notices; no vendor implementation artifacts |
| Selection | `selected_by_default=false`, `render_role=none`, `automatic_submission=false`; presence of a component is never activation |

The producer's source manifest covers the entire compiled dependency closure,
including any `m0` sources, generated/checked-in headers and vendored UAPI files
actually consumed by the frozen transport build. Hashing only
`tools/gc520/transport/` would omit inputs used by its current Makefile.
Build provenance and approved qualification fields are checked against policy
outside the candidate receipt, as the existing Mesa validator does. A rewritten
receipt that repeats a trusted-looking profile/source string is not provenance.

The file inventory is an exact allowlist. Missing, extra, duplicate, escaping,
special-file or unexpected symlink payloads refuse. File/directory ownership
and permissions must match the trusted image layout. Archive sources, if used,
must be retained regular files, bounded in bytes/extraction size and validated
before publication; avoid FIFOs, source substitution and permissive umask
inheritance. Reuse existing image path/file-validation helpers and producer
policy conventions rather than building a second installer.

## 3. Keep four different truths separate

1. **Observed numerical behavior:** the measured GC520 OVER model matches the
   captured state and synthetic colors. It does not assert that an arbitrary
   generic source-over runner implements that oracle.
2. **Exact diagnostic behavior:** the frozen runner's case registry says which
   packets, formats/layouts, comparisons, fences and cleanup behavior it actually
   implements. The old nearest-rounding oracle can still correctly report a
   mismatch on measured hardware; preserve that result. Packaging cannot turn
   `state=8,error=-74` into an executable `over_ready=true` feature.
3. **Build compatibility:** the new ELF was compiled and statically checked
   against particular headers/toolchain/kernel inputs. The legacy running
   `6.18.60-dirty` evidence does not automatically qualify the source-built
   `6.18.60-lumenos-cma256` image or another compiler/ELF.
4. **Live qualification:** the actor validated an exact binary/profile/kernel
   context for a specific workload and recorded its outcome. A model/revision
   string, cached historical PASS or installed-file hash alone cannot establish
   the current context or renderer/display capability.

Current evidence scope is numerical OVER for the measured profile, owned-RAM
CLEAR/COPY, and same-device cross-client cached-GEM PRIME COPY in both roles.
Owner CPU readback after fence is not scanout, asynchronous foreign dependency
stress or display retirement. Rotation, CSC/NV12, foreign-exporter import,
compositor and sustained 60 fps remain unavailable. Evidence for a later rung
adds a new narrow record; it does not raise a generic `gpu_qualified` flag.

Actor attestations should bind the exact executable and workload/input digests,
profile and effective feature words, kernel/driver context to the extent
actually measured, fence/readback results, and the external kernel-health and
observer evidence. If a kernel binary identity was not measured, retain that
unknown explicitly; do not synthesize it from `uname`. Host-only saved-data
verification cannot authenticate a staging action or kernel-health observation.
Public release data can carry sanitized attestations; original operator evidence
stays separate and is never copied wholesale into a generic rootfs.

## 4. Build and packaging phases

1. **Default disabled:** no GC520 executable/component is required or selected;
   the current image contract remains valid. An explicit future diagnostic build
   option is separate from graphics-profile selection. No implicit opt-in from
   a nearby archive or a stale build directory.
2. **Compile-only:** build the frozen producer in a fresh dedicated directory
   using the locked cross toolchain. Run host vector/fake-backend checks as
   host code. Do not execute the ARM diagnostic, including `--help`, through
   binfmt/chroot, and do not call DRM during the build. Host readelf checks
   and staged dependency analysis remain distinct from target loader/runtime
   qualification.
3. **Stage immutable payload:** install into a fresh sibling directory under
   the versioned prefix, validate every file/ELF/license fact and write the
   deterministic receipt. Publish only after all checks pass. No `current`
   renderer selector, autostart unit, udev grant, privilege expansion, device
   node, probe/submit hook or compositor environment change is added.
4. **Image inspection:** extend `image/check-image-profile.py` to compare the
   installed and output receipts, trusted producer policy, actual files and
   build-kernel/UAPI contract. Emit the same receipt as top-level `gc520` in
   `build-components.json`; include its installed files in `files`.
5. **Release inspection:** extend `scripts/package-system.py` to require and
   compare the receipt whenever the diagnostic build is selected, with exact
   artifact hashes and explicit sources/licenses. Reject a pre-integration image
   paired with a newly copied GC520 lock. Disabled builds must not silently
   acquire unexpected payloads/claims from previous outputs.
6. **Reproducibility and boot:** normalize only through the existing reviewed
   deterministic recipe. Do not embed wall-clock hostnames/paths, capture dates
   or live probe data as generated receipt fields. Use source epoch and sorted
   deterministic records. Rerun two clean builds for changed inputs; retain
   failures without post-hoc repair. Hardware cold boot remains a separate
   user-watched qualification.

Expected implementation files, **not edited by this increment**: future
`build/locks/gc520.json` and a narrow preparation/validation helper;
`image/build-image.sh`, `image/check-image-profile.py`,
`scripts/package-system.py` plus their existing tests. Source/transport behavior
and result-schema changes stay with the serial owner. No held lemonshatter
Rust/SDP file is needed for packaging a diagnostic into the image.

## 5. Installer display and eventual activation boundary

Lemonshatter may eventually display the validated component identity and
`diagnostic only / inactive` status alongside the externally pinned release.
The currently registered host-only preparation report does not expose a GC520
receipt, and this document adds no command or report field. Its current notice
is all that is wired. Any report extension needs a versioned parser/backend
review; any unavoidable held-file registration change comes to the user gate
before application.

Receipt parsing never opens DRM, submits a test or selects a renderer. A future
live runner must discover device nodes by driver/platform/profile identity,
validate the exact reviewed context, keep lease/fence ownership and fail closed
on ambiguity. It cannot reuse a historical card number, auto-retry a failed
submit, reset graphics or fall back to partially drawn frames. This runtime
adapter is outside this plan and needs the separate serial display rungs.

## 6. Acceptance checks before implementing the optional component

| Check | Required result |
| --- | --- |
| Default diagnostic-disabled build | Baseline unchanged; no new executable, service, selector or capability claim |
| Enabled build, valid frozen inputs | Exact files/receipts/producer scope agree throughout the existing chain |
| Wrong producer, case registry, profile, UAPI or ELF bytes | Refuse publication; no relaxed scope or fallback |
| Copied identity strings with substituted files or licenses | Refuse based on trusted input identities and real bytes |
| Missing receipt, receipt/build-component disagreement, or stale image plus new lock | Refuse the enabled release |
| Unknown/extra case, invalid paths, symlinks, special files, permissive modes | Refuse the component |
| Old-oracle failure or blocked allocation record | Preserve failure; no derived renderer/foreign-import PASS |
| Changed kernel/toolchain/runtime context | Historical scoped evidence stays historical; no inherited live PASS |
| Two-clean-build comparison | Exact new image/release file identity or honest FAIL |
| Frontend display alone | No native invocation, probe, write or activation capability created |

Next owner input needed before code: a frozen transport release with its exact
case/result registry, complete producer dependency manifest and approved
evidence-to-binary mapping. No new hardware measurement is requested here.
