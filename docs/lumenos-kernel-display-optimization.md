# Mirror kernel/DTS/image optimization assessment — 2026-12-05

Scope: read-only examination of our source-built 6.18.60-lumenos-cma256 kernel,
actual output DTB/config, image/UI configuration, and primary documentation. No
device access, clock changes, repo edits, package installation, or hardware tests.
Mesa implementation remains codex's lane; BSP implementation remains the research
agent's lane. Held lemonshatter files are untouched.

## Decision

Keep the qualified GL/DMABuf path as the baseline. The best next investigation in
this lane is **live DDR/GPU/CPU clock and allocation evidence under the real UI +
video workload**, followed by eliminating needless full-screen rendering passes
and excess retained buffers. There is no PXP to enable on this SoC. There is a
separate Vivante 2D core worth investigating, but exploiting it is a new
userspace/interop path, not a kernel option. Keep CMA256 and the existing panel
mode until measurements justify changing either.

No evidence here proves a DDR bottleneck, CMA exhaustion, or an improvement over
the original Android Mirror. A 30fps/EOS success establishes a useful baseline;
it does not measure remaining GPU/memory headroom or sustained thermal behavior.

## 1. PXP and the separate 2D GPU

**PXP is not an i.MX8MM hardware resource.** Our actual built DTB contains no PXP
node. The pinned mainline `drivers/media/platform/nxp/imx-pxp.c` matches only
`fsl,imx6ull-pxp` and `fsl,imx7d-pxp`; `CONFIG_VIDEO_IMX_PXP` is unset. Enabling
that driver cannot create a missing engine. NXP's release feature matrix also
omits Mini from its PXP-supported SoCs. See [NXP release notes, PXP feature
matrix](https://www.nxp.com/docs/en/release-note/RN00210_LF6.6.52_2.2.2.pdf).

Both actual built GPU nodes are active: `/soc@0/gpu@38000000` and
`/soc@0/gpu@38008000`, `vivante,gc`, with etnaviv built as a module. Claude's
existing hardware record identifies GC600 rev4653 and a GC520 2D rev5341. Keep
those runtime model/revision identities in any experiment: NXP family documents
use different marketing model names, including GC320/NanoUltra, so names alone
are not a reliable capability contract.

The 2D core could be a useful alternative for conversion/rotation/composition,
but an active etnaviv node does not provide a V4L2 M2M converter or a ready-made
GStreamer/Weston g2d path. The external/BSP researcher should answer:

- Which concrete library/driver submits to THIS 2D core? Can it coexist with
  etnaviv on the GC600 without a conflicting GPU driver stack?
- Can it import Hantro's actual two-plane linear NV12 DMABufs, including stride,
  plane offsets, fences and colorimetry, and produce rotated RGB in one pass?
- Does its output import into our existing GBM/KMS compositor without CPU copies,
  implicit extra conversions, or broken synchronization?

Benchmark the complete pipeline, including the additional RGB buffer write and
subsequent compositor read. Moving work to 2D does not automatically reduce DDR
traffic. Do not infer that the original Mirror used PXP.

## 2. DDR — a concrete gap in assuming automatic busfreq

The **actual built** config has `CONFIG_ARM_IMX8M_DDRC_DEVFREQ=m`,
`CONFIG_DEVFREQ_GOV_USERSPACE=y`, and no devfreq performance governor. Its active
DDRC DT node has the clocks/compatibles, but **no `operating-points` or
`operating-points-v2`**. The only OPP references in this built DTB are CPU OPPs.

The exact pinned `drivers/devfreq/imx8m-ddrc.c`:

1. Queries TF-A using the DDR DVFS SMC get-frequency-count/info interface, failing
   if firmware does not support it.
2. Calls `dev_pm_opp_of_add_table()`, which requires a DT OPP table, then filters
   its rates against firmware-supported values.
3. Selects **`DEVFREQ_GOV_USERSPACE`**, not ondemand. This driver has no automatic
   load-driven bandwidth governor in that probe path.

Consequently, on this unmodified built DTB it cannot complete that probe as a
working DDR devfreq controller, even if the preserved firmware has the SMC API.
Firmware/bootloader DT fixups or a different live DTB must be considered when
checking the unit. No conclusion about its current DDR rate follows from this
offline fact. It may already run at a high boot-established rate. An absent DDR
devfreq device is not proof that DDR is slow.

Do NOT transplant EVK OPP tables or force DRAM clocks through debugfs/devmem.
DDR transitions depend on this board's trained timing/firmware interface; such a
change is qualitatively different from choosing a CPU governor. First collect
live clocks under idle and load. Record clock-parent/divider relationships: the
driver converts DRAM core Hz to firmware MT/s using a factor of four, so a raw
clock number must not be mislabeled as memory transfer rate.

There is already a potentially useful observer in the artifact:
`CONFIG_FSL_IMX8_DDR_PMU=m`, an active `ddr-pmu@3d800000`, and perf support.
If the live driver is already bound, enumerate its exposed events and use the
matching hardware event definitions to compare traffic/stalls; do not assume
every counter directly measures bytes. No reason to change clocks before that.

Also inspect GPU and CPU clocks/thermals. The etnaviv driver snapshots its core
clock as a base and has thermal frequency scaling; GPU PLL assignment is not
proof of effective core rate. Both GPU nodes assign an 800MHz PLL parent, which
must not be reported as a measured GC600/GC520 operating frequency or used as an
overclock justification. CPU default governor in the artifact is schedutil.

## 3. CMA256 — headroom to measure, not an established bottleneck

Both actual config and DTB independently select 256MiB. DT uses a **dynamic,
reusable default CMA pool** without a hard-coded physical address; rpmsg's
existing reservation is preserved. This is an artifact property, not proof the
live unit has booted this candidate. First check `uname -r`, live DT and
`CmaTotal`/boot log; kernel command-line overrides also matter.

At 1920x1080 (also the pixel count of portrait1080x1920), tightly packed examples:

| Buffer | One frame | Illustrative retained pool |
|---|---:|---:|
| RGBX8888 | 7.910MiB | triple-buffered:23.730MiB |
| NV12 | 2.966MiB | sixteen frames:47.461MiB |
| YUYV/UYVY | 3.955MiB | four frames:15.820MiB |

These exclude padding, codec references/auxiliary buffers, camera pools, scanout,
retired buffers waiting on fences, and temporary conversion allocations. The
pool counts are examples, **not observations of this pipeline**.

Crucially, normal etnaviv GEM objects use shmem pages (`etnaviv_gem.c`), not an
automatic physically contiguous allocation per GPU texture. Hantro uses
`vb2_dma_contig_memops`; scanout/capture also need their actual allocator paths
counted. Avoid adding every RGB/tiled GPU allocation to a claimed CMA total.
Camera capture tmpfiles and process RSS likewise are not automatically CMA.

Observe minimum CmaFree, actual DMABuf sizes/owners, kernel allocation failures,
retained queues, and stop/restart recovery across repeated sessions. CmaFree
alone does not prove availability of one suitably contiguous extent. CMA
debugfs/sysfs instrumentation is **not enabled** in this artifact; ordinary
debugfs is enabled. Additional instrumentation would be a separate build.

Hold256 pending evidence. If real allocation failures show fragmentation or
insufficient headroom, compare a separately identified larger profile; increasing
to512 is not a generic performance optimization on a2GiB board. CMA is reusable
for suitable movable allocations, but growing it changes memory-allocation
constraints elsewhere. Reducing excessive queues/retention can be more useful.

## 4. Panel and LCDIF — known60Hz, preserve geometry pending evidence

Actual built panel-timing:

- Pixel clock148,500,000Hz; active1920x1080.
- Horizontal front/sync/back80/80/120: total2200.
- Vertical front/sync/back5/15/25: total1125.
- `148500000 / (2200 * 1125) = 60Hz` exactly.
- Weston owns `transform=rotate-90`, `mode=current`, `scale=1`; do not also rotate
  the kernel image to try to accelerate it.

The SoC DTSI's LCDIF assigned pixel clock starts at24MHz, with500MHz/200MHz
assigned AXI/APB roots. **24MHz is not the intended running panel clock**:
`mxsfb_crtc_mode_set_nofb()` calls `clk_set_rate(..., crtc_clock * 1000)` for the
chosen mode. Check live DRM mode and clock summary before diagnosing a wrong
LCDIF clock from the initial assigned-clocks property.

Nominal active RGBX scanout reads alone are about474.6MiB/s at60Hz,237.3MiB/s
at30Hz, excluding padding/arbitration and all rendering/video traffic. These are
byte-count estimates, not measured bandwidth. Lowering refresh could reduce
scanout traffic, but valid panel/bridge/DSI clock ranges and stable operation at
30Hz are unknown; no safe timing edit follows from this calculation.

Prefer limiting **content updates** when idle and rendering video at its actual
cadence while retaining the known60Hz mode. Static frames can still scan out at
60Hz without repainting the whole UI at60fps. That saves rendering work without
claiming it halves fixed scanout traffic. Keep the existing left-edge clip as
pending-exact-evidence: live mode, test pattern, panel identity/specification and
bridge settings before any porch/timing patch.

## 5. Weston g2d — possible separate experiment, not an ini switch here

NXP documents its Weston g2d renderer as a2D GPU compositor in its
[graphics guide](https://www.nxp.com/docs/en/user-guide/UG10159.pdf). That supports
investigating the BSP path, not assuming Debian Weston14 exposes the same
`use-g2d=1` extension. Our image explicitly launches the stock DRM/GL renderer
and qualifies live GC600 evidence; there is no integrated g2d renderer/library.

A replacement needs a pinned compatible compositor module/fork plus its2D
userspace/kernel ABI and licensing/deployment review. Its DMABuf/format/fence
interop with Hantro, Mesa clients and KMS must be demonstrated. In particular,
do not assume a vendor Galcore-dependent library can simply share the current
etnaviv-owned GPU resources. Ask the BSP researcher for the concrete dependency
matrix; no duplication of that implementation lane here.

If pursued, preserve our current GL profile and test g2d as an isolated,
explicitly selected compositor profile with separate readiness evidence and
fallback. A g2d profile must not satisfy a gate that claims a live GL renderer.

## 6. Qt/image — useful low-risk choices and release prerequisites

Current image launcher already forces Wayland/EGL and OpenGL RHI, sanitizes
overrides, and enables QSG_INFO. Keep that controlled environment. The planned
pinned Mesa profile must be applied AFTER sanitization to both Weston and the
UI client; matching compositor libraries do not prove the Qt client uses them.
Check the actual client's GL renderer/library maps and first frame independently.

Qt chooses a render loop based on platform/driver. Record the chosen loop with
`qt.scenegraph.general`, then compare basic vs threaded under the same workload
if there is a scheduling/latency problem. Do not hard-code either as an
unmeasured universal speedup. Keep vsync by default. See
[Qt6.8 scene graph](https://doc.qt.io/qt-6.8/qtquick-visualcanvas-scenegraph.html).

UI-side candidates: avoid unnecessary full-screen translucency, offscreen
ShaderEffectSource/layers, hidden animated content, and redundant repaints;
profile before adding effects. Black pixels behind the mirror glass do not by
themselves require an alpha-enabled desktop surface. Preserve alpha where it is
actually needed to composite a separate video surface. Qt documents the cost of
translucency/extra offscreen passes in its
[performance guidance](https://doc.qt.io/qt-6.8/qtquick-performance.html).

Before first release, UI source should request the intended GLES2 surface format
before QGuiApplication creation, qualify its Shapes renderer on this GLES2
device, and record its actual scene-graph backend. Its clock currently updates
every second: choose visual update cadence intentionally rather than assuming
all animation must run every refresh. These are UI-owner changes, not edits here.

The inspected Debian Qt6.8.2 multimedia package supplies the FFmpeg backend;
installing QtMultimedia is **not** proof it uses codex's qualified GStreamer
Hantro/NV12 path. Keep that player/backend integration explicit before routing
video through QML VideoOutput. Do not lose the known path to simplify packaging.

## Ranked next actions and evidence request to Claude

1. **Read-only baseline under idle, qualified video, then video+representative
   UI:** release/cmdline/live-DT identity, effective DDR/GPU/display/CPU clocks,
   thermal state, memory/DMABuf/CMA minima, actual mode. Establish whether the
   live unit is the legacy kernel or the new cma256 candidate.
2. **Low-risk UI/runtime changes:** preserve the pinned approved Mesa prefix,
   prove the client's GLES path, reduce unnecessary effects/repaints, and use
   bounded buffer queues. Measure throughput, input latency and p95/p99 frame
   timing, not only mean fps.
3. **Conditional clock/CMA work:** act only on demonstrated low-clock throttling
   or allocation pressure. DDR OPP/firmware qualification is a separate reviewed
   task; no board timing guesses. Instrument before resizing CMA.
4. **Independent2D experiment:** request BSP dependency/capability matrix, then
   compare end-to-end passes, traffic, power and quality against current GL.
5. **Panel30Hz:** last, contingent on exact panel timing limits and stable
   user-watched qualification. Keep geometry fix separate from this hypothesis.

Small useful later evidence bundle (Claude runs, read-only; **not run by me**):

- `uname -r`, `/proc/cmdline`, live DT DDRC properties and panel timing;
  `/proc/meminfo` MemAvailable/CmaTotal/CmaFree at idle/load/repeated restarts.
- Already-mounted debugfs clock summary at idle and video/UI load, including
  dram/core/pll/alt/apb, gpu/core/shader/bus, display clocks; do not mount/change
  governors for this initial capture.
- Existing `/sys/class/devfreq/*`: canonical device links, governor,
  available_frequencies, cur/min/max_freq. An absent DDR entry is relevant.
- DDR/etnaviv/Hantro/LCDIF/CMA boot and runtime errors; existing thermal zones,
  cooling states and CPU frequency/policy bounds sampled during load.
- Existing DRM state/connector modes (identify LCDIF by platform path), current
  scanout format/stride, live compositor/client renderer identity and timestamps.
- Existing DMABuf inventory, sizes/exporters/retention before/after stop/restart.
  If DDR PMU is already present, enumerate events first; choose counter units
  from the matching driver/hardware definitions before drawing bandwidth claims.

Compare the same media, orientation, UI, camera state and steady thermal period.
Record dropped/late frames, frame-time percentiles, startup/wake/input latency,
CPU/RSS and external power if available. To say we beat the original Mirror,
we need an equivalent original-workload baseline; do not reflash merely to
manufacture one without a separately agreed hardware procedure.

## Exact local evidence

Pinned source root:
`/fast-pool/home-ril3y/agent-mail/lemonshatter-install-assessment-20261205/kernel-full-02/linux-source/linux-6.18.60/`.
Source-built artifact root is the sibling `kernel-full-02/dist/`.

- `drivers/devfreq/imx8m-ddrc.c`: firmware query, DT OPP gate, userspace governor.
- `drivers/opp/of.c`: absent DT OPP table refusal.
- `arch/arm64/boot/dts/freescale/imx8mm.dtsi`: GPU/DDRC/PMU/display clocks.
- `drivers/media/platform/nxp/imx-pxp.c`: actual match table.
- `drivers/gpu/drm/etnaviv/etnaviv_gem.c`: shmem buffer allocation.
- `drivers/gpu/drm/etnaviv/etnaviv_gpu.c`: base clocks/thermal scaling.
- `drivers/media/platform/verisilicon/hantro_drv.c`: contiguous VB2 queues.
- `drivers/gpu/drm/mxsfb/mxsfb_kms.c`: modeset pixel clock programming.
- `drivers/perf/fsl_imx8_ddr_perf.c`: DDR PMU support.
- Actual `dist/config`, `dist/imx8mm-mirror.dtb`, `dist/kernel-build.json`.
- Repo `kernel/imx8mm-mirror.dts`, Weston ini and UI launcher; separate UI main.cpp.

`artifact-audit.json` beside this report records the actual artifact identities,
selected raw DT properties/config and derived arithmetic used here. This is an
offline source assessment, not runtime qualification of the source-built kernel.
