# LumenOS GC520 enablement: overlays, PiP and rotation

Analysis date: 2026-12-05/06. Status: **mainline userspace prototype recommended; hardware operation and performance not qualified**. Intended repository path: `docs/lumenos-gc520-enablement.md`.

The GC520 is a worthwhile target for this UI. The concrete route is an etnaviv DRM 2D client followed, if measurements justify it, by a Weston renderer using that client. Linux already has the submission and sharing interfaces. Neither the current Mesa Gallium driver nor the managed Weston GL renderer automatically uses the GC520. No new kernel API, galcore installation, or replacement of the qualified GC600 path is justified at this point.

The strongest potential benefit is **NV12 directly into a rotated RGB destination**, avoiding the GC600's NV12-to-tiled-YUYV intermediate, or damage-limited composition of cached UI surfaces. A separate 2D rotation of an already composed fullscreen RGB frame can add bandwidth and latency instead. Overlay/PiP is therefore the right workload to test, but not an automatic win.

No target command, GPU submission, package installation, compositor change, image build or hardware write was performed for this report. Shell network lookup is unavailable in this environment and no live SSH endpoint/configuration is present. Current binding/features/idle evidence has been requested from Claude. Historical binding is not a new live probe; the outstanding capture must be attached before declaring the core available under load. The query-only collector beside this document is prepared, not target-executed.

## Evidence and concrete capability boundaries

The reported unit has a GC600 rev4653 at `38000000.gpu` and a GC520 rev5341 at `38008000.gpu`, both bound to etnaviv. The report in `video-path-investigation-20261205/claude-rgb-bridge-results-20261205T194924/RESULTS.txt` identifies the second core, but supplies complete feature words only for the GC600. This proves neither the GC520's current idle state nor every requested operation.

Claude's existing-artifact relay confirms that both GPU nodes are retained in `gpu-optimization-20261205/prebuilt-imx8mm-mirror.dts`; the independent kernel/DTS follow-up `docs/lumenos-gc520-followup.md` agrees on the aggregate DRM device and userspace gap. **No new panel/video session is authorized for this evidence update.** Idle-versus-under-load measurements remain deferred to the next authorized, user-watched session. Existing snapshots must not be relabeled as a fresh live probe.

Correct the stock comparison explicitly: this same i.MX8MM unit used **Vivante** silicon under its original firmware. There is no evidence for an Adreno/MDP path on this unit. Keep the observed core identity GC520 rev5341; a datasheet's GC320-class marketing description does not authorize substituting another model's feature profile. Likewise, the external-research document's stronger phrases “vendor-stack only” / “practically unreachable” must not be read as a kernel limitation: the inspected mainline2D UAPI already exists. A stock G2D-capable Weston renderer is absent, while a new etnaviv userspace backend is a concrete development path. Neither bandwidth saturation nor a GC520 performance advantage has been measured.

The inspected Linux 6.18.60 source has a database entry with the following **full identity**, not merely model/revision:

| Field | Database value |
|---|---|
| model / revision | `0x520 / 0x5341` |
| product / customer / eco | `0x5202 / 0x204 / 0` |
| major features | `0xe02c7eca` |
| minor0 / minor1 / minor2 | `0xe9399eff / 0xfe1fb2db / 0xcedf0080` |
| minor3 / minor4 / minor5 | `0x10800005 / 0x20000000 / 0x00020880` |
| minor6 / minor7 | `0 / 0x00001000` |
| minor8 through minor11 | all zero |

`etnaviv_fill_identity_from_hwdb()` matches all five identity fields before replacing capability data. The live kernel may contain additional patches. **Use its GET_PARAM results as the effective capability input; do not overwrite them with this table.** Source: Linux `etnaviv_hwdb.c:42–79,265–294`, hashed in `source-identities.json` beside this document; [stable kernel source](https://git.kernel.org/pub/scm/linux/kernel/git/stable/linux.git/tree/drivers/gpu/drm/etnaviv/etnaviv_hwdb.c?h=v6.18.60).

Decoding that entry with the inspected register definitions gives:

| Capability bit | Set? | Consequence for the prototype |
|---|---|---|
| major PIPE_2D / PIPE_3D | yes / no | Select this core for 2D; it is not a second GLES renderer. |
| YUV420_SCALER / FAST_SCALER / NO_SCALER | yes / yes / no | Scaling is a credible candidate, not a measured throughput guarantee. |
| minor0 2DPE20 | yes | Use the PE2.0 source-format and alpha state conventions. |
| minor2 FULL_DIRECTFB / YUV_STANDARD / YUV_CONVERSION | yes / yes / yes | Alpha and standard YUV conversion have source-level support indicators. |
| minor2 2D_MULTI_SOURCE_BLIT | **no** | Do not use this older bit as proof of a multi-source batch. |
| minor3 2D_MULTI_SOURCE_BLT_EX / minor5 MULTI_SRC_V15 | yes / yes | Extended capabilities need their own validated encoding and limits. |
| minor3 ROTATION_STALL_FIX | yes | An erratum-related indicator, not proof of every rotate/filter combination. |
| minor5 2D_ONE_PASS_FILTER_TAP | yes | Does not establish that NV12 + scale + rotate + blend can fuse. |
| minor4 2D_COLOR_SPACE_CONVERSION | no | Do not confuse a newer CSC feature with basic YUV_CONVERSION. |
| minor9 PE2D_LINEAR_YUV420_OUTPUT | no | RGB output first; do not promise NV12 output. |

The feature decoder and exact input words are in `hwdb-profile.json`. Generic register definitions describe NV12, rotation, alpha and YUV control state, but are **not a per-revision conformance certificate**. Begin with sequential source-over operations; multi-source fusion is a later optimization. The [Etnaviv 2D register database](https://github.com/etnaviv/etna_viv/blob/master/rnndb/state_2d.xml) is a useful implementation reference, which must be pinned to a commit before code generation or vendoring.

## The existing mainline path

1. Open the explicitly selected etnaviv render node. Enumerate core indices with `DRM_IOCTL_ETNAVIV_GET_PARAM`; bind by complete identity and PIPE_2D. Do not assume core index one, or require `renderD129`.
2. Import DMA-BUFs through DRM PRIME. A DMA-BUF carries storage, not its pixel layout: require separately validated fourcc, modifier, dimensions, plane fds, offsets, strides, allocation bounds, colorimetry and producer completion. Initial support is LINEAR XR24/AR24 and later LINEAR NV12 only.
3. Create a 2D pipe and command stream. Submit `.pipe = selected_core_index` and `.exec_state = ETNA_PIPE_2D`. Those fields have different meanings. Use BO handles and relocations, never physical addresses or `/dev/mem`.
4. Mark source BOs READ; mark the destination READ|WRITE for blending and WRITE for a proven overwrite. Keep implicit synchronization enabled initially. Retain each producer buffer until its GPU read completes; never requeue a VPU capture buffer just because submission returned.
5. Export/retain a completion sync_file for the consumer, or wait with a finite deadline before presenting. Honor buffer release before destination reuse. CPU reference initialization/readback needs the relevant CPU cache synchronization protocol as well as completion waits.

These are already supported by `etnaviv_drm.h`, `etnaviv_gem_submit.c`, `etnaviv_gem_prime.c`, and `etnaviv_buffer.c`. Submission uses a scheduler for the chosen core; imported/shared BO reservations carry read/write dependencies. Explicit in/out fence fds also exist. Cross-core work can overlap **when buffer dependencies allow it**; a shared output can serialize it. DMA-BUF import is not a claim that every format/modifier or scanout allocation is usable by both cores.

The command parser already recognizes DRAW_2D and address-bearing 2D states. In this source it runs on the non-MMUv2 submission path; MMUv2 skips that parser. Preserve existing MMU/relocation protections. A missing command or an invalid buffer must not be “fixed” by removing validation. Sources: [submit](https://git.kernel.org/pub/scm/linux/kernel/git/stable/linux.git/tree/drivers/gpu/drm/etnaviv/etnaviv_gem_submit.c?h=v6.18.60), [PRIME](https://git.kernel.org/pub/scm/linux/kernel/git/stable/linux.git/tree/drivers/gpu/drm/etnaviv/etnaviv_gem_prime.c?h=v6.18.60), [command parser](https://git.kernel.org/pub/scm/linux/kernel/git/stable/linux.git/tree/drivers/gpu/drm/etnaviv/etnaviv_cmd_parser.c?h=v6.18.60).

There is existing mainline-interface sample code: libdrm's `tests/etnaviv/etnaviv_2d_test.c` enumerates a PIPE_2D core, submits rectangle clears and checks RAM pixels. Its example is **not** an alpha/NV12/rotation benchmark and must not be silently run as a read-only probe: it submits GPU commands. Audit any reused address relocation flags and update them for actual destination writes. [Pinned sample revision](https://android.googlesource.com/platform/external/libdrm/+/18dbf64e61e8952c602f2067c08a2121d6c38c80/tests/etnaviv/etnaviv_2d_test.c).

Mesa 26.3.1's `src/etnaviv/drm` has similar low-level primitives, but Gallium's winsys chooses a 3D-capable core and constructs a 3D pipe. A public, versioned 2D helper built against libdrm-etnaviv is preferable to calling private symbols inside `libgallium`. The current image launcher explicitly requires Weston's GL renderer and GC600; a future 2D renderer needs its own opt-in readiness contract, not a forged GL readiness result.

## What to implement for each operation

| Operation | Concrete implementation | Qualification still needed |
|---|---|---|
| UI fills/copies | PE2D clear/bitblt, clipped rectangles, LINEAR RGB BOs | Correct byte order, pitch, offset, bounds, cache flush and completion on this core. |
| Alpha overlays | Sequential premultiplied ARGB source-over onto an opaque RGB destination; reuse cached client surfaces and damage | Per-pixel/global alpha, opaque fast path, edge rounding, clipping, overlapping surfaces and buffer age. One command submission can contain several operations without implying one memory pass. |
| RGB rotation | Source/destination rotation state into the final oriented target, with transformed rectangles | 90/180/270, mirror semantics, odd dimensions/stride restrictions and actual orientation on glass. A post-composition full-frame rotate is a separate A/B, not the preferred architecture. |
| YUV→RGB | PE2.0 NV12 source, Y/UV plane address+stride state, standard YUV control, RGB destination | Plane offsets, range/matrix/chroma siting, decoder padding/crop, color accuracy; no assumption that programmable arbitrary CSC exists. |
| PiP | Import decoded LINEAR NV12, crop/scale into the PiP destination rectangle, combine rotation with that draw if verified | First test CSC, scaling and rotation separately, then every proposed combined path. Filtering may require multiple passes/intermediate storage. |

The older X.Org Armada implementation is valuable prior art for compositing and video filtering, not a drop-in Weston solution. Its available fork's Xv path uses a vertical intermediate for some scaling cases and explicitly excludes some clipping registers during filter blits. It is not evidence that this GC520 can do every operation in one pass, and its listed video formats do not establish this unit's NV12 path. See [driver description](https://github.com/VCTLabs/xf86-video-armada), [Xv implementation](https://github.com/VCTLabs/xf86-video-armada/blob/devel/etnaviv/etnaviv_xv.c).

**Required extension is userspace first:** a small `liblumenos-etna2d` operation encoder and test client, then a GStreamer transform for measured PiP preprocessing and/or an etnaviv-2D Weston renderer. The library is a proposed new component, not something already supplied by Mesa. Initial Linux changes: **none**. If testing exposes a precise missing capability, submit a minimal reproducible command stream and failure before proposing a kernel fix. No evidence currently identifies such a required fix.

Qt Quick still uses the GC600 to render text/effects into client surfaces. A 2D compositor can blend those surfaces; it does not make the Qt scene graph or camera gesture inference execute on GC520. Require actual exportable LINEAR client buffers initially. Reject unvalidated tiled/compressed/TS layouts rather than reading them as linear. A forced linear resolve may consume the expected gain.

## ACCEL-BACKEND interface with the mirror compositor

This section reconciles the driver lane with [the compositor design](lumenos-compositor-design.md), specifically its `probe`, `validate_frame`, `prepare_frame`, `compose`, `retire` contract. It is an **internal API proposal**, not an implemented library, a public libweston ABI, or a capability approval. Build the eventual adapter against the exact image's Weston14 ABI.

The shell owns roles, scene generations, z-order, input, logical geometry and deadlines. The renderer adapter owns output leases, damage/buffer-age history and presentation. The etna2d backend owns import validation, hardware operation selection, command encoding and completion. Only that backend enumerates the core index or emits registers. No raw command stream or GPU address appears in a shell/controller request.

Use a complete-frame interface with opaque handles; the following is pseudocode, not a binary-compatible header:

```c
probe(renderer_render_fd, allocator_contract) -> CapabilitiesV1;
validate_frame(FramePlanV1, CapabilitiesV1) -> ValidatedPlan | Decline;
prepare_frame(ValidatedPlan, OutputLease) -> PreparedFrame | PrepareError;
compose(PreparedFrame) -> Submission | SubmissionError;
retire(Submission, output_retirement_state) -> RetirementProgress;
```

Every plan includes its schema version, frame ID, scene generation, monotonic deadline, logical1080×1920/native1920×1080 sizes and the single logical-to-native output mapping. Surfaces have an immutable buffer-generation lease; actual fourcc/modifier; per-plane FD reference/offset/stride/allocation extent; visible size and crop; destination and conservative clip; opacity; premultiplied/opaque semantics; matrix/range/chroma metadata; acquire synchronization; and painter order. NV12 planes can share an FD. FDs are retained objects within this process, or explicitly transferred with SCM_RIGHTS across a process boundary; integer FD values in JSON are not handles.

The target lease includes allocator identity, actual LINEAR XR24 layout, pitch/extent, content-valid generation or buffer age, previous-use completion and KMS release ownership. Preserve the allocator's padding/alignment contract; do not manufacture a target layout from1920×1080 alone. Initially reject source/destination aliasing and unproven modifiers, auxiliary tile-status layouts, masks, perspective transforms and color modes. Acquire/release references are never inferred from a successful import.

Internally lower supported surfaces to three semantic operation families:

| Operation | Inputs and semantics | Backend responsibility |
|---|---|---|
| `composite_surface` | RGB/ARGB source, source crop, destination/clip, constant opacity and premultiplied source-over | Opaque-copy fast path or correct destination read/modify/write; ordered overlap; all global and per-pixel alpha factors applied exactly once. |
| `blit_with_rotate` | Source layout and crop, destination/clip, orthogonal source-to-native mapping, scaling/filter policy | Validate the complete combination, preserve the requested orientation and filter quality, and disclose any intermediate pass. This is not an instruction to rotate the entire composed frame. |
| `nv12_convert` | Retained Y/UV planes, visible crop, explicit supported color interpretation, RGB destination rectangle and transform | Validate plane bounds/chroma alignment and the combined CSC/scale/rotation support. Do not expose an independent “NV12 supported” flag as proof of every combination. |

These are operations **inside a validated frame**, not three independently callable compositor methods that can partially draw before discovering an unsupported upper layer. `nv12_convert` may lower directly to a final destination, or to an explicitly budgeted intermediate plus another operation. `blit_with_rotate` may be the geometric lowering of `composite_surface`; it must not cause the same surface transform or opacity to run twice. The capability result describes tested operation tuples: source/destination formats and modifiers, alpha mode, transform, filter, color interpretation and relevant size/alignment limits. It also names tested core identity and importer/backend versions. Unverified tuples decline.

`validate_frame` examines **every visible layer** and returns an immutable plan tied to those buffer/layout generations and a capability generation. It snapshots descriptor metadata and obtains stable lease references; any later generation change invalidates it. Return machine-readable decline reasons, such as `unsupported_modifier`, `unsupported_csc_transform`, `source_aliases_target` or `resource_budget`. No output work is submitted. `prepare_frame` retains/duplicates the actual FD references, imports all needed BOs, obtains a reusable bounded target and verifies that the validated leases/layouts are unchanged. On failure, unwind only resources not in flight; submit no output work.

`compose` enqueues asynchronously and returns an owned completion token/fence, the output lease and operation/pass summary. Keep the Wayland dispatch thread free of unbounded GPU waits. Preserve implicit dependencies initially; explicit acquire fences augment the verified path. Record selected core, operation counts and intermediate bytes without logging pixels. A submit error can be **ambiguous**: the inspected kernel has an error path after a job was queued while creating an output sync_file. Therefore an ioctl error is not proof that no memory was written. Quarantine that target and retain all possibly referenced input leases until completion or confirmed context recovery; mark the backend degraded. A timeout or process exit does not itself cancel a GPU job.

`retire` is nonblocking progress tracking: source leases may be released when their GPU reads finish, while the output lease remains held until the relevant scanout retirement/reuse condition is met. Imported buffers used by further consumers retain their own references. Discarding a stale frame/layout generation must still retire its in-flight resources. A target touched by a failed/ambiguous job cannot be handed to GL as a clean reusable output.

At the repaint boundary choose either an entirely supported GC520 frame or the existing whole-frame GC600 GL path, with a recorded decline reason. Do not mix GL and2D writes to the same target without a separately proven ordering/lifetime contract. On failure after submission, keep a known valid displayed frame and transition through recovery; do not immediately redraw into the quarantined target. A proposed new2D readiness/profile record must identify actual2D operation/import/fence evidence and must not claim the existing GC600 GL gate passed.

Keep the PiP preprocessor experiment separate from this complete-frame API: it is a producer-side media transform yielding an ordinary RGB surface with its own acquire/release contract, not a half-frame compositor backend. It must not silently alter the decoder graph or managed-player registration. Camera gestures remain shell/controller input events; the backend consumes bounded scene generations, never camera control, focus policy, filenames or shell commands. Measure gesture-to-present latency through the same frame ID and presentation feedback, separately from capture/inference.

Before a hardware adapter is enabled, host-side state-machine tests should establish: an unsupported topmost surface causes zero submissions; changed buffer/capability generations invalidate a validated plan; FD closure/reuse cannot substitute different storage; prepare failures unwind references without publishing an output; and failed/ambiguous submissions preserve leases and quarantine the target. Simulated GPU completion must not free an output still used by scanout. These are acceptance requirements for the future implementation, not tests claimed to exist today.

## Integration choices, in priority order

**M0 — query and RAM-only correctness harness.** Pin source/license identities, query the full target identity, and implement bounded clear/copy first. Extend to alpha and RGB rotation, then NV12 CSC, scaling and combinations. Keep all display ownership out of this milestone. A GPU job is a hardware workload even without scanout; it requires a later authorized test session.

**M1 — optional PiP preprocessor under the existing GL compositor.** Produce a LINEAR RGB DMA-BUF that the current Weston imports. This is the smallest end-to-end experiment and can remove the GC600 YUV tiler for that source, but adds RGB write/read traffic and a producer-consumer boundary. Preserve decoder/renderer/library isolation and do not add hidden CPU fallback. Measure before building a general renderer.

**M2 — Weston 2D final-composition renderer.** Render the background/video and ordered Qt surfaces directly into a correctly oriented, scanout-compatible LINEAR RGB target. Reuse Weston DRM ownership, output damage, buffer age, presentation/release and seat lifecycle. Transform each draw into physical output coordinates rather than composing portrait RGB and rotating the entire result afterward. Need buffer import/capability feedback, alpha/color handling, damage replay, fences and output capture integration. Keep one renderer responsible for the final frame; mixing arbitrary GL and 2D writes into its BO requires explicit coordination.

Support only proven transforms/formats initially. If any surface is unsupported, either keep the entire output on the existing qualified GL path or decline starting the opt-in test. Do not silently invoke Pixman or CPU conversion and call it accelerated. General GPU effects remain client-side; a complex scene may be faster with GL.

**M3 — optimize batching/filter fusion or hardware overlay use only after M2.** Distinguish a Weston surface from a KMS hardware plane. The captured LCDIF primary is RGB-only and lacks rotation; an RGB overlay plane was also enumerated, with constraints. No NV12 direct scanout is created by enabling GC520. A preoriented RGB plane could be investigated separately, retaining the known plane/alignment limitations.

The NXP Weston fork has a real g2d renderer, including blend/rotation and NV12 paths: [NXP renderer source](https://github.com/nxp-imx/weston-imx/blob/weston-imx-14.0.2/libweston/renderer-g2d/g2d-renderer.c). It calls a separate g2d API; this is not an existing mainline-etnaviv backend. Porting useful renderer structure to a DRM 2D library is possible subject to source/license review. Installing libg2d does not make mainline Weston/etnaviv expose that API.

**Do not install galcore on this unit.** Conventional vendor galcore/libGAL/libg2d replaces the kernel interface/resource owner and needs a matched userspace/Wayland stack. Coexistence on disjoint cores is a separate kernel resource/DT/power/IRQ/MMU qualification project, not two packages sharing one device. Cost is at least a second kernel-driver integration, userspace ABI integration, buffer/fence interoperability and complete display/video regression qualification. There is no measured fps benefit or engineering-hour estimate here; inventing one would be misleading. The existing etnaviv API avoids this replacement cost.

## Why overlays can help, and why they can lose

For an ARGB source-over covering area A at rate F, a simple 2D model reads `4AF` source bytes, `4AF` destination bytes and writes `4AF`: **12AF bytes/s** before cache, padding and compression. A 320×160 widget at60Hz is about36.9 MB/s; four nonoverlapping widgets about147.5 MB/s. A fullscreen transparent surface with the same visible widget content can approach1.493 GB/s for that operation if the entire rectangle is blended at60Hz. Accurate damage/opaque regions and cached content matter as much as the engine choice. Black pixels do not make an ARGB surface opaque automatically.

A separate fullscreen RGB rotation reads+writes eight bytes/pixel: **497.7 MB/s at30Hz, 995.3 MB/s at60Hz**. It does not eliminate the existing final composite. Prefer combining orientation with final composition when the operation is verified. Continuous 32-bit LCDIF scanout at60Hz remains about497.7 MB/s regardless of video cadence.

An illustrative native-size 640×360/30fps opaque PiP, excluding decode, final framebuffer and scanout costs common to the alternatives:

| Simplified path | Data-only model |
|---|---:|
| GC600 NV12→YUYV intermediate, then YUYV sample | `(1.5+2+2)AF` =38.0 MB/s |
| GC520 NV12→RGBA intermediate, then GC600 RGBA sample | `(1.5+4+4)AF` =65.7 MB/s |

The second path moves **27.6 MB/s more** in this simple case. It may still improve scheduling/GC600 headroom; it is not inherently lower bandwidth. Direct GC520 final composition avoids the extra RGBA handoff. A full-resolution source shrunk to PiP changes the arithmetic because conversion/tiling and filtering touch different areas; measure actual passes and allocations rather than scaling these numbers blindly. The adjacent `bandwidth-cases.json` makes the assumptions explicit. No claim of DRAM saturation follows from these estimates.

GC600 and GC520 have separate schedulers but share memory/power resources. Running both may contend with VPU, camera DMA and CPU workloads or heat the package enough to throttle. On the live legacy kernel, CMA is128MiB; the separate256MiB candidate has not been established as running. A small PiP does not guarantee a small decoder allocation pool. Record actual allocation sizes and bounded queue depth.

## Read-only evidence collection before any GPU test

`query-cores.py` opens only an explicitly selected etnaviv render node read-only and issues GET_PARAM. The reviewed driver returns cached identity without runtime-resuming the GPU. It reads runtime-PM status/counters from sysfs and prints JSON; it does not allocate BOs, mmap, submit, program counters, change clocks or read debugfs.

Relay command, **prepared but not run by this review**:

```sh
timeout 10s python3 query-cores.py /dev/dri/renderD128 > gc520-cached-identity.json
```

Keep the command exit status and stderr. Permission/driver errors are failures, not evidence that the core is absent. Validate the render node on the live boot rather than assuming its number. Attach read-only sysfs driver bindings for both platform devices, kernel identity and process/session context. Repeat cached identity/PM snapshots before/during/after an already-authorized workload, clearly naming it.

`/sys/kernel/debug/dri/*/gpu` is not a passive idle probe: `etnaviv_gpu_debugfs()` calls `pm_runtime_get_sync()`, wakes the core, then reads live registers. Snapshot sampling can miss short jobs and perturbs PM state. “DMA stuck” with an unchanged idle command pointer alone is not a hang verdict. GET_PARAM and PM suspension do not supply a utilization percentage. The kernel exposes a PE `PIXELS_RENDERED_2D` performance signal, but using per-submit PM requests programs measurement hardware; that belongs to the later test phase. Prefer per-core job tracing plus fence timings to establish whether existing video actually submits GC520 work.

## Exact later measurement plan and decision gates

Record software hashes, full identities/effective feature words, buffer layouts, kernel/CMA, clocks under load and thermal state for **every** row. No source-buffer or allocator fallback is allowed without a separate result label. Fix queue depth and use the same clip/scene/visual quality for comparisons.

| Phase | Workload and comparison | Required evidence / stop condition |
|---|---|---|
| P0, no scanout | RAM clear/copy, 257×193 and aligned variants; then premultiplied alpha ramps at0/1/127/128/254/255, clipped/overlapping rectangles | CPU oracle, guard regions, exact RGB matches where arithmetic permits; declared rounding tolerance otherwise. Reject out-of-bounds/unknown layout before submit. Stop on fault/timeout. |
| P1, no scanout | RGB90/180/270 and mirror; asymmetric corner labels, differing pitches/offsets, padded widths | Compare transformed pixels and guards; do not infer angle from enum name. Test reuse and interleaving on two contexts. |
| P2, no scanout | Synthetic LINEAR NV12601/709, supported range, color bars/chroma edges; then actual decoder buffers | Validate CSC first, then scale, then rotate, then combinations. Compare to a declared reference and account for hardware filtering. Unsupported range/matrix/crop must reject or use the qualified GL path. |
| P3, no scanout | GC520 alone, GC600 GL equivalent, both concurrent; PiP320×180,640×360,960×540; 1/4/8 ARGB widgets320×160; full1080×1920 rotation control | At least300 warm frames +3000 measured operations per point, batch size1 and production batch. Completion-fence p50/p95/p99, CPU time, jobs/core, memory use, clocks, thermal and faults. A process timeout alone does not prove an in-flight GPU job stopped; wait/recovery evidence is required. |
| P4, supervised panel | Existing GL baseline versus M1 versus M2, video-only then Qt overlay/PiP scene; video30fps, UI30/60Hz; later camera+gesture input | Full-portrait asymmetric clip plus frame IDs, actual output viewport, Wayland presentation/DRM pageflip intervals, missed deadlines, source EOS/frame count, user-confirmed upright pixels. Sink fps alone cannot pass. |
| P5, supervised endurance | Chosen path30min then longer soak, bounded VPU/Qt/camera pools; repeated surface resize/hide/show and suspend/resume if separately authorized | No new GPU/MMU/reset/pageflip errors, no leaks/CMA exhaustion, correct release/fence ordering, stable clocks/thermal and input-to-present tail latency. |

For a60Hz UI, use16.67ms as the presentation deadline;30fps video has33.33ms source cadence. Report p95/p99 and missed frames, not just average engine throughput. For interaction, correlate a timestamped injected UI event with its first presented frame; camera-to-action timing additionally includes capture/inference and must be reported separately. Run A/B/A to expose thermal/order bias. DDR PMU counters require driver-grounded event units before conversion to bytes/s.

Only Claude's later user-watched, tone-first bounded seat session may take over the panel. Retain one compositor, independent console/SSH recovery and deterministic console restoration. Do not alter firmware, raw disks, held Rust files, or default graphics selection to run these comparisons.

Promote a path only after pixel correctness and synchronization pass, then a reproducible workload gain: for example ≥20% lower p95 composition time **or** fewer missed60Hz deadlines under the actual combined UI scene, with no unacceptable color/alpha regression, input-latency increase or sustained thermal penalty. This is a proposed acceptance criterion, not a measured result. If preprocessing loses but final 2D composition wins, ship the latter only; if both lose, retain GL and the useful diagnostic harness.

## Image and ownership handoff

Keep the production/managed GC600 GL path, selected Mesa prefix and current profile gate unchanged. Package the query tool and future harness as opt-in diagnostics; keep any new 2D library/backend private and versioned until qualification. Pin source commits, generated register inputs, licensing, compiler/options, fourcc/modifier contracts and CPU-oracle results in its receipt. Preserve stock Mesa/GLVND and the existing INSTALL partition allowlist.

After qualification, add an explicit `etna2d-test` profile and readiness record with full core identity, actual 2D backend/library mappings, supported operation/layout list and fence/presentation checks. Do not weaken the current GC600 GL gate to accommodate it. `codex-mirror-2` owns shared image/media integration; this report and query source are isolated handoff artifacts. No galcore, kernel patch, autostart or profile promotion is included.

Open gates: live full GC520 identity/feature capture; availability under actual video/UI load; pixel-correct alpha/CSC/rotation/scaling combinations; cross-core/VPU synchronization and layout compatibility; measured workload benefit. **The executable mainline route is concrete; the performance claim remains a testable hypothesis.**
