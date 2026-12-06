# LumenOS GPU optimization: measured limits and next gains

Offline review, 2026-12-05. Intended repository destination: `docs/lumenos-gpu-optimization.md`.

The first priority is to qualify the **actual full-panel video + Qt scene**, then reduce unnecessary repainting and blending. Keep the working Hantro → linear NV12 DMA-BUF → Mesa 26.3.1/GC600 → Weston path. Direct NV12 scanout, a generic GPU performance governor, and removing a supposed Hantro detile are not available configuration wins on the inspected stack.

This review performed no target access, hardware test, clock/governor change, package installation, service operation, or image modification. Proposed device measurements belong to Claude's supervised sessions. Runtime qualification of the existing candidate remains separate from production-image qualification and the install/restore HOLD.

## Evidence and the baseline's limits

The qualified archive is `mesa-26.3.1-nv12-r1.arm64.tar.xz`, SHA-256 `71de3e04dac44500128e1d004bad4f394394c05b18548c71cd9fe9ca5d0ae8ee`. The on-glass capture `onglass-capture-025929` proves real Mesa 26.3.1/GC600 rendering, the four private candidate DSOs mapped into Weston, successful two-plane LINEAR NV12 import, natural EOS after 30.0014 s, and approximately 30 fps with zero reported sink drops. These are sink statistics, not physical flip counters or long-term stability results.

**The video did not cover the portrait panel.** `trace.log:460–461` sets the video viewport from 1920×1080 to **1080×607**; the parent window is 1080×1920. Video covers about 31.6% of panel pixels. Full-panel portrait playback has about 3.16 times that visible textured area, although the decoded source pixel count can remain unchanged. The runtime gate is valid for the tested graph; it does not establish full-portrait + Qt performance. The reported fill/overlay demo exited 1 and supplies no alternative successful benchmark.

The supplied glmark2 scene rates and score 36 are useful workload warnings, not a universal application fps ceiling. Their raw run identity, clocks, temperature, swap policy and concurrent workload are not part of this review's frozen inputs. The blur prohibition is sensible; it does not prove every translucent or simple shader operation is equally expensive.

Local evidence, with copied source files and hashes, is under `/fast-pool/home-ril3y/agent-mail/gpu-optimization-20261205/`:

- `source-identities.json`: 17 source/config snapshots; `bandwidth-model.json`: arithmetic below.
- `prebuilt-kernel.config`: extracted directly from the shipped Image's embedded IKCONFIG, rather than inferred from the repository config.
- `prebuilt-imx8mm-mirror.dts`: decompiled shipped DTB, with decompiler diagnostics retained separately.
- Shipped Image SHA-256: `97c5b8a87d5b7f56a3e64510bd12bca6de7e0aa86edc23f1292f7fd9280e225a`; DTB: `1f0702287ff95611776b89f42c665684706ed8c025a9bb42292e4deffe15dc41`.

Kernel code inspected is the staged Linux 6.18.60 tree and relevant repository patches; a new live DT/module/clock snapshot is still needed to establish the current running instance. The staged Mesa source is the build-r5 26.3.1 candidate with the reviewed YUV-tiler reset fix. Weston behavior was cross-checked against 14.0.2 source. Qt recommendations use official 6.8 documentation and must be checked against the actual packaged Qt version.

## Priorities

FREE means configuration, content or scheduling changes without a driver rebuild; it does not mean zero engineering cost or zero power cost. CHEAP means a small application/integration change. DEEP means driver/compositor/backend work or a new build requiring qualification. Gains are hypotheses until the named comparison is measured.

| Priority | Class | Change | Expected benefit and confirmation |
|---|---|---|---|
| P0 | CHEAP | Measure the intended full-portrait clip with the real Qt overlay | Establish missing baseline; record destination rectangle, presentation timing and combined workload. Do this before claiming more fps or changing drivers. |
| P1 | FREE/CHEAP | Stop needless UI frames; share a deliberate 30 fps ambient/UI cadence, with short interactive bursts only if measured | Avoid 60 compositor redraws for a 30 fps video; may also avoid repeated video tiler work. Compare video-only, static Qt, animated Qt at 30/60. |
| P2 | FREE/CHEAP | Reduce translucent area/layers; pre-bake static glow and, where acceptable, ambient darkening | Reduce fill/blend/extra FBO work. Compare identical scene with/without scrim/effects; verify actual pixels and Qt/Weston damage. |
| P3 | FREE | Author an ambient ladder: 1080×1920 at 30/24/15, and 720×1280 at 30/15 | Lower source rate/resolution saves decode/tiler traffic. 24 fps has uneven cadence on this 60 Hz panel; 15/30 divide evenly. Judge motion and text independently. |
| P4 | CHEAP | Pause decode and animations when absent; retain last frame or use a still image | Save most ongoing video/render activity; scanout continues until the display is actually powered down. Measure wake latency and thermal steady state. |
| P5 | FREE inspection; conditional change | Check actual clocks, thermal cooling state, CPU policy and DDR activity | Find underclock/throttling or competing camera work. There is no evidenced GPU/VPU devfreq governor to set to performance. Do not overclock or defeat thermal protection. |
| P6 | CHEAP | Preserve DMA-BUF and renderer provenance through Qt integration | Prevent a regression to software decode, CPU texture uploads or CPU conversion. Positive renderer and negotiated buffer evidence are required in each process. |
| P7 | FREE experiment | Try `gbm-format=rgb565` in an isolated compositor profile | Potentially halve framebuffer storage/scanout bytes, not all pipeline bandwidth. Verify actual framebuffer format, render-shadow format, gradients and glyph quality; retain XRGB8888 if banding is objectionable. |
| P8 | CHEAP/DEEP | Measure repeated NV12 tiler work and RGB render-shadow resolves | Identify real extra passes before attempting to eliminate them. Source shows both mechanisms; sampled runtime counters/trace are needed to quantify cost. |
| P9 | DEEP | Qualify a separate GC520 2D backend capable of fused conversion/rotation | Strong architectural candidate for avoiding YUYV and RGB-resolve intermediates, but no compatible current compositor/backend is established. Prove one correct full-frame operation before a port. |
| P10 | DEEP | Explore the existing RGB alpha overlay with pre-rotated buffers | Could decouple a static UI from video, but increases scanout reads and has important driver constraints/quirks. Not a direct NV12 solution. |
| P11 | DEEP | Custom multi-plane NV12 sampling or a specialized rendering helper | Potentially avoid the YUYV intermediate. Hardware formats, plane texture import, shader limits and synchronization need proof. Low priority after the working 30 fps path. |

## Video and display hypotheses

### Direct scanout: no for decoded NV12; RGB overlay does exist

The captured `modetest-mxsfb-drm.txt` lists primary plane 33 with `RG16/XR24`, and **overlay plane 35** with `XR12/AR12/XR15/AR15/RG16/XR24/AR24`. All listed modifiers are LINEAR. Neither plane offers NV12 or rotation. Therefore the premise “single plane, no overlay” is incorrect for this captured device. The premise “no YUV scanout” is correct.

The local `mxsfb_kms.c` confirms RGB formats, a LINEAR-only modifier predicate, and `DRM_PLANE_NO_SCALING`. Weston plane assignment checks buffer/plane suitability and transforms. A fullscreen unoccluded decoded NV12 buffer still fails the format requirement, and a logical portrait RGB client still needs its transform handled. Merely hiding the UI cannot make the current video bypass the GPU. [Weston 14.0.2 plane assignment](https://raw.githubusercontent.com/wayland-mirror/weston/14.0.2/libweston/backend-drm/state-propose.c).

A DEEP option is to produce physical-orientation RGB scanout buffers and a separately pre-rotated alpha UI buffer, then validate plane use. The GPU still converts video; the overlay may save repeated UI composition. The local overlay code has a documented 64-byte address workaround and no scaler; do not treat plane enumeration as proof of artifact-free production overlay support. Check current plane capabilities again, actual plane assignment, top-line pixels, transparency and bandwidth. A full-screen ARGB overlay adds another continuous display read; it can lose to composition.

### Separate 2D core: real hardware, no automatic GL offload

The captured GPU summary identifies **GC600 rev 4653 at 38000000.gpu** and a distinct **GC520 rev 5341 at 38008000.gpu**, reported as 2D. Do not rename the second core GC320 or assume another Vivante model's feature set. The low-level etnaviv interface defines `ETNA_PIPE_2D`, and the kernel submit ABI accepts a 2D execution state. That is an access building block, not a finished CSC/compositor API or proof of every rotation/format combination.

The two cores are components of one etnaviv DRM device in the inspected interface; a second render node is not required to expose the2D core. In the staged userspace `etna_gpu_new(dev, core_index)` queries each core through the same fd. Command submission has two independent fields: `.pipe = gpu->core` selects the GPU core index, while `.exec_state = priv->pipe->id` selects2D/3D execution state. `ETNA_PIPE_2D=1` is not permission to assume core index1 is always the GC520: enumerate and identify it. Existing renderD128/card0 evidence is compatible with both cores; it is not evidence that the2D core is absent. The actual core identity/command support must still be established before running a custom2D workload.

In the staged Mesa source, `etnaviv_drm_winsys.c:43–72` explicitly chooses a GPU with `PIPE_3D`; `etnaviv_screen.c:1140` creates `ETNA_PIPE_3D`. `etnaviv_cmd_stream.c:219` submits that pipe's execution state. The current GLES compositor does not automatically distribute blits to the separate GC520. In particular, the YUV tiler/RS engine programmed on the selected GC600 must not be confused with work on the second core.

GL is not literally Weston's only renderer: upstream 14.0.2 includes CPU Pixman and a no-op test renderer. It has no g2d renderer build option; Pixman is not an accelerated 2D alternative. The current GL module is proven by the runtime log; an exhaustive inventory of all installed target modules was not supplied. The old staged rootfs without Weston is not authoritative for packages later installed on the target. [Upstream options](https://raw.githubusercontent.com/wayland-mirror/weston/14.0.2/meson_options.txt), [renderer sources](https://raw.githubusercontent.com/wayland-mirror/weston/14.0.2/libweston/meson.build).

NXP's **separate weston-imx fork** has a real g2d renderer: it opens a g2d handle, maps NV12 DMA-BUF formats, and requests blit/blend/rotation operations. This establishes an alternative implementation worth evaluating, not a compatible binary plug-in for the current upstream Weston. Its libg2d backend, kernel/device ABI, buffer import/cache synchronization and actual GC520 operations need separate qualification. A vendor API name does not establish mainline etnaviv compatibility. The external/BSP lane owns that compatibility investigation. [NXP 14.0.2 g2d renderer](https://raw.githubusercontent.com/nxp-imx/weston-imx/weston-imx-14.0.2/libweston/renderer-g2d/g2d-renderer.c).

A DEEP mainline option is a dedicated etnaviv 2D helper/renderer. First prove exact NV12 planes/strides, RGB output, combined CSC + 90-degree rotation, supported alpha semantics, buffer lifetime and fences on this core. Then compare end-to-end traffic and latency against the existing candidate. If it can fuse video conversion/rotation directly into the LINEAR RGB output, it could avoid both the YUYV intermediate and the tiled-RGB resolve. A theoretical full-panel1080p30 floor for that simplified chain is about **0.933 GB/s**, versus the existing model's1.182/1.680 GB/s without/with RGB resolve. This is an architectural opportunity, not an observed gain: separate blends, caches, alignment and backend copies could erase it. Qt still needs its own GL scene rendering unless the application architecture changes.

### Sampling: NV12 → tiled YUYV → RGB, not a hidden RGB conversion FBO

The staged Mesa path is explicit:

1. `etnaviv_texture.c:272–329` rejects NV12 as sampler-compatible and allocates a tiled `PIPE_FORMAT_YUYV` texture.
2. `etnaviv_yuv.c:29–76` builds a two-plane NV12 YUV-tiler job targeting YUYV.
3. `etnaviv_rs.c:988–1019` emits the YUV tiler state, including the reviewed RS_CONFIG reset.
4. The compositor samples the resulting texture and renders RGB, applying its output transform.

An external EGLImage API does not imply direct two-plane sampling inside the driver. `EXT_YUV_target` is not a switch that removes these driver steps. No software NV12→RGB staging copy is required in the qualified graph, but the GPU intermediate remains. Its idealized write+read cost is 4 bytes/source-pixel, about **249 MB/s at 1080p30**. Eliminating it is a DEEP texture/import/shader change, not a capsfilter.

There is a second, distinct RGB intermediate worth measuring. `etnaviv_screen.c` disables LINEAR_PE by default; `etnaviv_resource.c:99–159` rejects unsupported linear render targets and allocates tiled render shadows; `etna_resource_get_render_compatible()` selects them. LCDIF needs LINEAR output. Thus a tiled RGB render target followed by a linear resolve is expected on this configuration. This is not Weston's separate optional 16F color-management shadow. The qualified Weston log does not report a 16F shadow. Keep SDR/current color setup; do not enable HDR/extra color passes as an optimization. Do not force Mesa's experimental `linear_pe` feature as a production shortcut. Measure actual resolve traffic first.

### Tiled decoder output: wrong target for this H.264 path

The actual G1 capture enumerates **NV12 only**. `imx8m_vpu_hw.c` uses the linear NV12 decode format for the i.MX8MM G1 variant and does not attach the i.MX8MQ G1 postprocessor. G2 has different tiled formats and codec paths. Generic decoder pad-template tiled formats do not show that this G1 H.264 stream is producing them.

The successful trace imports two linear planes directly. No Hantro detile pass is established here. Mesa `etnaviv_screen.c:700–718,791–793` explicitly exposes/accepts **LINEAR only** for the YUV tiler. Adding a caps string cannot add a new tile-layout importer. G2/HEVC or new modifiers would be a separate DEEP project, not a free improvement to the measured H.264 path.

### Content authoring

The fixed panel mode caps presentation at60Hz. A90-degree coordinate mapping is required to make logical portrait upright on the physical raster; **a separate full-frame rotation pass is not mandatory**. The working Weston GL path can fold that transform into the same textured draw used for composition. Keep that fusion; do not add `glvideoflip`, a CPU transpose, or a second FBO solely because orientation is required. A hypothetical2D path should likewise prove combined CSC + rotation rather than splitting them into two jobs. Repeating a30fps source at60Hz does not create60 unique video frames.

Native portrait avoids inappropriate letterboxing/cropping and wasted encoded areas; **1080×1920 and 1920×1080 contain the same number of pixels**. It does not remove the physical output transform. At equal full-panel coverage, changing orientation alone promises no bandwidth saving. The captured G1 H.264 range is up to 3840×2160, so portrait dimensions are within the reported range; qualify the actual encoder profile, level, reference count and resulting stream instead of assuming every portrait clip works.

Prefer 8-bit 4:2:0 H.264 for this established path. Keep a low-complexity reference set and test natural content; the earlier synthetic clip had one reference despite the requested four. Lower bitrate reduces storage/network/bitstream traffic and sometimes decode work, **not uncompressed frame-buffer bytes at fixed resolution/fps**. At 8 Mbit/s the compressed input is about 1 MB/s, far below the modeled pixel traffic. Reducing source resolution to 720×1280 cuts source pixels by 55.6%, while full-size output writes and scanout remain.

## Clocks, memory and thermal behavior

The shipped Image's extracted config has `CONFIG_DRM_ETNAVIV_THERMAL=y`, CPU default `schedutil`, CPU performance available, generic devfreq enabled, and **DEVFREQ_GOV_PERFORMANCE unset**. More importantly, the inspected etnaviv directory contains no devfreq registration. `etnaviv_gpu.c` uses base clock rates and thermal `freq_scale` (states 0–6); clock updates divide rates or use hardware fscale. Hantro uses clocks/runtime PM, not an evidenced per-VPU devfreq governor.

The actual shipped DTB assigns an **800 MHz GPU PLL**, with the GPU core clock assignment's requested rate left as zero, and **600 MHz G1/G2 clocks** through the VPU block controller. Those assignments do not prove live core/bus rates or thermal state. Do not replace them with a generic 1 GHz DTS from another revision. Inspect the clock tree and cooling states under the real workload. CPU performance can be a temporary comparison when CPU time is limiting; it is not a GPU clock control and can consume thermal headroom needed by the GPU.

The kernel's MC1.0 “disabling TS” path is a correctness workaround. Raw FAST_CLEAR hardware bits do not prove effective Mesa TS use. Preserve fixes, including the YUV RS_CONFIG reset; do not force TS, clocks, thermal states, implicit synchronization or fence bypasses to chase benchmarks. A governor change that heats the shared package can make sustained performance worse.

### Bandwidth model: useful floor, not proof of saturation

Let source pixels be S, panel pixels P=2,073,600, decoded frame rate D, composite rate R, tiler-job rate T, and scanout H=60. Ignoring padding/cache/compression, pixel traffic in bytes/s is approximately:

`S × (1.5D + 3.5T + 2R) + P × (4R + 4H)`

These terms cover NV12 decode writes, NV12 tiler reads + YUYV writes, YUYV texture reads, RGB output writes and continuous XRGB scanout. If the tiled RGB render shadow is resolved to LINEAR, add roughly `8 × P × R` for a full-image RGB read+write. For T=R=D and full-panel video:

| Source / rate | Without extra RGB resolve | With one full RGB resolve |
|---|---:|---:|
| 1080×1920 / 30 | 1.182 GB/s | 1.680 GB/s |
| 1080×1920 / 24 | 1.045 GB/s | 1.443 GB/s |
| 1080×1920 / 15 | 0.840 GB/s | 1.089 GB/s |
| 720×1280 / 30 | 0.940 GB/s | 1.438 GB/s |
| 720×1280 / 15 | 0.719 GB/s | 0.968 GB/s |

These are decimal GB/s, modeled transfers, **not measured DRAM bandwidth**. They exclude reference-frame/motion-vector traffic, CPU and camera traffic, partial damage savings, memory-controller efficiency and tile-status/compression effects. Actual NV12 allocation is padded and includes more storage than visible Y+UV pixels. Scanout alone is about **498 MB/s** at XRGB8888/60 Hz even for a still frame. A further full-screen RGBA FBO write+read costs nominally 498 MB/s at 30 Hz or 995 MB/s at 60 Hz.

Do not conclude LPDDR4 is saturated from these numbers. Bus width, actual transfer rate, contention, burst behavior and measured controller counters are missing. A hypothetical 32-bit/3200 MT/s interface has 12.8 GB/s theoretical peak, which is not a measurement of this unit. The shipped config includes `CONFIG_FSL_IMX8_DDR_PMU=m`; discover the actual PMU/events and kernel support first. Counter units and multiplexing must be interpreted using `fsl_imx8_ddr_perf.c`, not a guessed bytes-per-event constant.

There is a source-grounded risk when UI runs faster than video: `etnaviv_texture.c:212–238` conservatively marks shared sampler resources changed; `etnaviv_context.c:735–751` clears that tracking on external flush. A still-shared video buffer may therefore be tiled again for another compositor frame. **T need not equal D.** A 60 Hz animated overlay over 30 fps video may increase both composition and tiler work. Instrument before changing invalidation; blindly caching shared DMA-BUF content can display stale frames or violate synchronization.

### RGB565 arithmetic and practical Mesa knobs

At1920×1080/60Hz, changing actual scanout storage from XRGB8888 to RGB565 reduces the idealized scanout read from497.664 to248.832 MB/s. If both the render target and its RGB resolve are genuinely16-bit, the full-panel30fps model becomes roughly **0.809 GB/s without**, or **1.058 GB/s with** a full RGB resolve, versus1.182/1.680 GB/s at32-bit. These are about32%/37% total model reductions, not50%. NV12 and tiled-YUYV traffic are unchanged. If an RGBA render intermediate persists, those16-bit-target estimates do not apply; record actual buffer formats instead of treating a config request as proof.

Weston's requested GBM format must be supported by both EGL/GBM allocation and the LCDIF plane; verify the selected EGL configuration and KMS framebuffer, not just the ini. RGB565 has only5/6/5 color precision, so the dark gradients and smooth scrims of this UI are particularly important quality tests. It does not change the panel mode or link pixel count. Do not introduce a CPU conversion to reach RGB565.

Retain default negotiated cache/tiling behavior initially. Existing debug options such as disabling TS/supertiling or forcing LINEAR_PE are diagnostic or experimental switches, not a supported production tuning checklist. Debug traces and forced flushes also change the measured workload. Keep ordinary shader/asset caching in a bounded writable cache directory, measure cold versus warm starts separately, and record effective features before comparing runs. Do not equate a populated shader cache with elimination of per-frame bandwidth.

## Weston and Qt Quick

The inspected `weston.ini` already uses DRM/GL, kiosk shell, XRGB8888, scale=1 and `rotate-90`. Preserve those working choices. `idle-time=0` disables automatic idle blanking; it does not by itself demand continuous rendering. Changing pageflip timeout or repaint timing does not create throughput. The current evidence does not establish 60 fps for a full-screen Qt scene over video: that requires a 16.7 ms combined-frame budget, versus 33.3 ms at 30 fps.

Weston has damage and opaque-region handling, but damage from moving full-screen video generally forces its visible area to be repainted. A static transparent overlay must still blend over changing video. Qt's opaque item classification helps **inside Qt**; Weston sees the exported Wayland surface and its regions. Painting an opaque widget inside a transparent full-screen Qt window does not automatically establish a tight protocol opaque region. Capture actual `set_opaque_region` and damage behavior. Never mark a transparent area opaque merely for speed. [Weston 14 GL renderer](https://raw.githubusercontent.com/wayland-mirror/weston/14.0.2/libweston/renderer-gl/gl-renderer.c).

For luminous widgets, use tight bounds, few overlapping translucent primitives and baked local glow/shadow images. A tiny glyph does not require a full-screen effect texture. If a fixed scrim can be authored into ambient clips, it avoids a separate UI scrim layer; do not insert a CPU video filter to accomplish this. Opaque panels can occlude the video beneath; a translucent black scrim cannot. Static UI buffer reuse saves Qt redraws but does not eliminate Weston's blending cost. One giant mostly-transparent surface can be expensive even when very few pixels are luminous.

Qt's renderer batches compatible geometry and distinguishes opaque from blended material. Reduce unnecessary clip/state changes, preserve batching, and inspect `QSG_VISUALIZE=overdraw` during diagnosis only. [Qt default renderer](https://doc.qt.io/qt-6.8/qtquick-visualcanvas-scenegraph-renderer.html). `layer.enabled` creates an offscreen texture and inhibits normal batching across the layer; dynamic large layers and effects add work. A deliberately cached, small, static layer can help a complex subtree, so this is a measurement rule rather than a blanket ban. [Qt Item layers](https://doc.qt.io/qt-6.8/qml-qtquick-item.html#memory-and-performance).

Keep cached glyphs/default Qt text rendering unless a specific text-quality test justifies otherwise; avoid constantly changing glyph sizes or reallocating huge image/texture resources. Preload the few needed assets, use bounded caches, and profile first-use shader/font stalls separately from steady-state fps. Avoid QQuickPaintedItem/Canvas paths for large animated regions unless a measured implementation proves otherwise. [Qt performance guidance](https://doc.qt.io/qt-6.8/qtquick-performance.html).

The current trusted launcher already sets `QT_QPA_PLATFORM=wayland`, `QT_WAYLAND_CLIENT_BUFFER_INTEGRATION=wayland-egl`, `QSG_RHI_BACKEND=opengl` and `QSG_INFO=1`. Start there; validate the **Qt process's own** renderer, library mappings and first visible frame. Weston's candidate Mesa does not automatically replace the Qt client's libraries. The launcher's sanitized environment deliberately removes arbitrary library overrides; integrate a pinned client runtime through the approved launcher rather than ad-hoc global LD_LIBRARY_PATH.

For `QSG_RENDER_LOOP`, use Qt's selected loop first and log it. Compare `threaded` against `basic` on the same scene if needed; threaded is the reasonable multi-core candidate, not a proven winner on this unit. Keep vsync/presentation pacing. Do not set `QSG_NO_VSYNC`, force animation speed or use the software backend to improve a score. [Qt render-loop selection](https://doc.qt.io/qt-6.8/qtquick-visualcanvas-scenegraph.html#scene-graph-and-rendering).

Most importantly, **Qt Multimedia/QML VideoOutput is not automatically the qualified Hantro pipeline**. Require the same stateless decoder, DMA-BUF and renderer evidence if embedding video or changing sinks. Keep the proven path while designing a supported video subsurface/compositor arrangement or a fully qualified Qt texture path. Kiosk-shell behavior with two unrelated fullscreen toplevels is not proof that one will overlay the other. A new integration must demonstrate that both video and UI remain visible and that no CPU-upload fallback appeared.

## Measurement order for Claude

All workload/display changes below are proposals, not commands executed by this review. Use the established user-visible heads-up, bounded session and console recovery. Capture a no-change baseline first; vary one item at a time. Do not run every experiment at once or automatically set every writable sysfs knob.

1. **Passive inventory during an existing supervised workload.** Record kernel/DT/module identities, compositor + Qt versions/maps/config hashes, and actual KMS planes/modifiers. Read any existing devfreq entries and their device links; absence is a useful result. Record CPU policies, thermal types/temperatures, cooling-device types/current states, runtime-PM status, available GPU/DDR debug counters and read-only clock summary. A missing/permission-denied query must remain distinguishable from zero load or an empty result. No debugfs register writes, no thermal override.
2. **Full-panel baseline.** Use an asymmetric portrait clip with corner labels, known source hash/profile and frame count. Verify viewport destination 1080×1920, crop policy, orientation and colors. Record sink EOS/drop stats **and presentation feedback/pageflip intervals**; retain monotonic kernel-log boundaries before startup through teardown. The GPU timer extension is absent in the successful log, so do not invent hardware GPU timestamps from unavailable queries.
3. **Combined UI matrix.** Same full-panel clip: video-only; static Qt; actual widgets + one scrim; bounded animations at 30 then 60. Record CPU time, per-stage timing and p50/p95/p99 presentation intervals, dropped/repeated frames and temperature. Run without diagnostic overlays for scoring; use overdraw/damage diagnostics separately. Aim to leave headroom below 33.3 ms for a 30 Hz scene, rather than operating just at the deadline.
4. **Content ladder / presence idle.** Compare matched 30/24/15 fps and lower-resolution source variants. Keep output mode at 60 Hz; do not invent panel timings to reduce scanout. Compare absent-state still/pause, wake latency and false motion. Motion-driven policy depends on the separately reviewed sensor implementation; it is not permission to enable an unqualified sampler.
5. **Clocks/heat and contention.** Record cold and sustained behavior through thermal steady state using the same real scene, then compare with camera/CV activity. If CPU-limited and a bounded CPU-governor comparison is separately approved, save/restore the original policy and retain thermal protections. Merely adding a GPU devfreq performance governor to Kconfig will not attach devfreq to etnaviv.
6. **RGB565 experiment.** Separate compositor configuration, with rollback. Confirm `RG16` in the actual scanout framebuffer, not only a requested config string. Record any render-shadow/extra resolve, colored gradients, dark scrims, skin tones and glyph edges. The panel link itself still has the same timing; this change affects memory storage/reads, not pixel count or LCD link refresh.
7. **Only after profiling: driver-level candidates.** Instrument YUV tiler kicks and tiled-to-linear RGB resolves; compare counts per decoded frame and per compositor frame. Investigate shared-resource invalidation and RGB overlay only if those costs dominate. Preserve correctness tests and a working candidate fallback. Bare KMS is worthwhile only if an equivalent workload demonstrably spends time in compositor policy rather than required conversion/rotation/resolve work; removing Weston cannot remove those hardware constraints.

No single currently supplied measurement establishes memory saturation, a throttled clock, full-panel 30 fps with Qt, RGB565 quality, or the benefit of a custom compositor. Those are the useful next questions; changing modifiers/governors that this stack does not implement is not.

## What would count as beating the original stack?

A30fps source cannot deliver more than30 distinct source frames/s by making the compositor run faster. Compare the intended full-panel scene using preserved frame order, presentation intervals, input-to-visible response, CPU use, sustained temperature/power, and UI fidelity. The user's stock-video smoothness report establishes a useful goal; it is not a quantified Android benchmark with which to compute a speedup. Keep the existing on-device software and backup/restore boundaries while the original-stack research lane gathers comparable evidence. Do not infer an Android win from glmark2 score36 or one successful letterboxed clip.
