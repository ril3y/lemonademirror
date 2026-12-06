# LumenOS — i.MX8M Mini HW Graphics/Video Offload Research

External, citable research for extracting maximum A/V performance from the NXP
i.MX8M Mini smart-mirror appliance (ambient video + a mostly-transparent Qt Quick
UI on a **portrait 1080×1920** panel, mainline Debian + kernel ~6.18 + Mesa 26.3
etnaviv + Weston GL-renderer).

- **Scope:** research/design only. No hardware was touched, nothing was flashed,
  no SSH. No user/project identity was sent to any external service.
- **Companion work:** two local agents are reading our own Mesa/kernel tree. This
  doc deliberately stays on **external, citable** facts + enablement guidance they
  can't get from the source tree, and flags every item that should be
  **verified in our source tree or on-device**.
- Date: 2026-12-05.

Confidence tags: **[DOC]** = documented/cited, **[INFER]** = reasoned inference,
**[VERIFY]** = must be confirmed in our tree or on device.
Cost tags: **FREE** (config/runtime), **CHEAP** (packaging/pipeline), **DEEP**
(driver/kernel/Mesa build or architectural fork).

---

## 0. TL;DR — prioritized levers

| # | Lever | Cost | Expected win | Confidence |
|---|-------|------|--------------|------------|
| 1 | **Drop the full-screen GPU blur** (already decided) and compose the translucent UI as flat ARGB over video; don't ask the GC600 for per-frame blur | FREE | Removes the 12fps bottleneck | [DOC] bandwidth-bound |
| 2 | **Pin DDR + NoC at max OPP** (governor=performance / QoS min-freq); confirm mainline devfreq isn't scaling DDR down under A/V load | FREE | Protects the suspected true ceiling | [VERIFY] |
| 3 | **Lower panel refresh to 30–40 Hz** for the mostly-static mirror | FREE–CHEAP | ~linear cut in scanout DDR read (the single biggest steady consumer) | [INFER] arithmetic |
| 4 | **Keep the NV12→GL external-texture zero-copy path** (VPU dmabuf → `EGL_EXT_image_dma_buf_import` → GLES external sampler); this is already near-optimal on mainline | FREE | Confirms current 30fps/0-drop is the right design | [DOC] |
| 5 | **Composite video on the LCDIF overlay plane, UI on the primary plane (or vice-versa)** so the display controller does alpha blend, not the GC600 | DEEP | Offloads compositing entirely — *but blocked by rotation + mainline mxsfb YUV/overlay limits* | [VERIFY] |
| 6 | **GC520 2D core for CSC+rotate+composite** — the headline idea | DEEP (fork) | Would offload video from GC600 — *but not reachable from the mainline etnaviv stack without replacing it with NXP's galcore/libg2d BSP* | [DOC]+[VERIFY] |
| 7 | HEVC(G2) instead of H.264(G1) to cut DDR | — | **Not a reliable win**; likely neutral-to-worse at equal quality | [DOC] |
| 8 | **There is NO PXP on this SoC** — do not design around it | — | Removes a dead-end from the plan | [DOC] |

The two structural facts that shape everything below:
1. **Memory bandwidth (shared LPDDR4) is the ceiling**, and the largest *steady*
   consumer at idle-UI is **display scanout**, not decode. Refresh rate and
   plane count move that number directly.
2. **The GC520 2D core is real but practically unreachable from a mainline
   etnaviv/Mesa stack.** The win the coordinator wants (offload video
   CSC/rotate/composite to GC520, leave GC600 for UI) is an **NXP-BSP
   architecture**, not a mainline one. See §2/§6.

---

## 1. PXP (Pixel Pipeline) — **not present on the i.MX8M Mini**

**Finding: the i.MX8M Mini has no PXP block. The ground-truth premise is wrong,
and no work should be planned around a PXP.** [DOC]

- The i.MX8M Mini datasheet's multimedia/graphics feature list names only the
  **GCNanoUltra 3D core** (1 shader, OpenGL ES 2.0, OpenVG 1.1), the **GC320 2D
  core**, the **LCDIF** display controller, and the **VPU** (decode
  1080p60 HEVC/H.264/VP9/VP8; encode H.264/VP8). **No PXP is listed.**
  (NXP i.MX8M Mini datasheet IMX8MMIEC; NXP block diagram.)
- The mainline PXP driver `drivers/media/platform/nxp/imx-pxp.c` only matches
  **`fsl,imx6ull-pxp`** and **`fsl,imx7d-pxp`** — there is no imx8mm compatible,
  and the DT binding describes PXP as living on "various i.MX SoCs from i.MX23 to
  i.MX7." The i.MX8M Mini is not in that family.
- PXP on NXP's 8-series shows up on e-reader-class parts (e.g. **i.MX8ULP**
  EPDC/PXP path), **not** the 8M Mini.

Consequence: the rhetorical "can PXP do NV12→RGB + 90° rotation to feed the
display and free the GC600?" has a hard answer — **no, because there is no PXP.**
That job falls to the GC600 (GL, current), the GC520 2D core (vendor-stack only),
or the display controller (no rotation). See §5/§6.

> **[VERIFY] source-agents:** grep our DT (`imx8mm*.dtsi`, our overlays) for any
> `pxp` node and confirm none probes; confirm `imx-pxp` is not built/loaded.
> This is a quick negative confirmation.

For reference, had a PXP existed, the mainline driver *does* support (for
imx6ull/imx7d): NV12/NV21/NV16 in+out, YUV420/422P in, RGB565/XBGR32 in+out,
**rotation 90/180/270 + H/V flip**, **YUV↔RGB CSC** (BT.601/709/2020/240M,
limited+full range), and decimation/scaling — but **no compositing/alpha-blend
in the M2M path** ("`/* no AS */`"). None of this applies to our SoC.

---

## 2. The separate 2D core (GC320 / etnaviv "GC520") — real, but hard to use

**Finding: yes, the SoC has a distinct 2D core, separate from the GLES2 core.
On-device dmesg (coordinator) and the datasheet agree. The problem is the
*software path*, not the silicon.** [DOC]

- Datasheet: a "2D engine, GC320, was newly added in the i.MX8M Mini compared
  with the i.MX8M." The 3D core is GCNanoUltra (OpenGL ES 2.0, OpenVG 1.1).
- Mainline DT (`imx8mm.dtsi`) exposes **two** `vivante,gc` GPU nodes:
  - `gpu_3d` @ `0x38000000` → etnaviv reports **GC600 rev 4653** (GLES2)
  - `gpu_2d` @ `0x38008000` → etnaviv reports **GC520 rev 5341** (2D)
  - (NXP's docs call the 2D block "GC320"; etnaviv's model register reads
    "GC520". Treat GC320 ≈ GC520 as the same block under two names.) [INFER]
- What a Vivante 2D core of this class can do, per etnaviv's own 2D docs: clears,
  lines, **BitBlt, stretch-blit (hardware scaling), multi-source blit**, and the
  video rasterizer does hardware scaling. NXP's **G2D API** exposes the same
  block's blit/**blend** (src-over, global alpha, pre-mult), **rotation**
  (destination rotate), source crop, and **YUV↔RGB CSC** (BT.601/709), with NV12
  as a supported layout (Y in plane0, UV in plane1, 64-byte align).

### The catch — two mutually-exclusive driver worlds

There are two ways to reach a Vivante GPU on i.MX, and they **cannot run at the
same time** because both bind the same GPU hardware: [DOC]

- **Mainline etnaviv** (what we run). The Mesa etnaviv Gallium driver is a
  **3D/GLES** driver. It *binds* the GC520 node, but it does **not** expose a
  general 2D blit/blend/compositor API to userspace. There is an optional
  **"2D pipe"** in Mesa etnaviv (Lucas Stach) whose documented purpose is
  **"fast planar and interleaved YUV buffer imports"** — i.e. a helper for YUV
  texture import, explicitly *optional* ("not all systems have a 2D capable
  core"). It is **not** wired into Weston's GL-renderer or GStreamer, and it is
  **not** a drop-in G2D/compositor. [DOC]
- **NXP vendor stack:** the `galcore` kernel module (out-of-tree, Dual MIT/GPL,
  **taints the kernel**) + NXP's closed GL driver + **`libg2d`**. This is what
  `imxvideoconvert_g2d` (GStreamer), `imx2d`/`imxg2d`, and Weston's
  **`g2d-renderer`** all require. Loading galcore conflicts with etnaviv
  (documented etnaviv probe failures `-16` until the Vivante driver is disabled;
  porting notes describe switching a board "from NXP galcore to etnaviv" as an
  either/or). [DOC]

**So the headline plan — "offload video CSC+rotate+composite to GC520, GLES2 UI
on GC600" — is an NXP-BSP design, not a mainline one.** On our mainline
etnaviv/Mesa/Weston stack today:

- There is **no** `imxvideoconvert_g2d`, **no** `libg2d`, **no** Weston
  `g2d-renderer`, and **no** separate 2D `/dev/dri` render node that does
  general G2D. [VERIFY — source-agents: confirm no libg2d / galcore / g2d
  GStreamer element is present or buildable in our tree.]
- Using the GC520 for compositing therefore means one of:
  1. **DEEP / architectural fork:** replace the mainline graphics stack on this
     SoC with the NXP BSP (galcore + Vivante GL + libg2d + Weston g2d-renderer).
     This gets hardware G2D CSC/rotate/blend *and* a g2d-renderer Weston — the
     literal "beat Lululemon the way NXP intended" path — but abandons mainline
     etnaviv/Mesa and taints the kernel. Also note **NXP's own
     `imxvideoconvert_g2d` and g2d-renderer have repeatedly measured *slower*
     than the GL path** in community reports (video "cannot reach 30fps" under
     g2d-renderer where GL-renderer could; overlay-plane assignment lost under
     g2d-renderer). G2D is not automatically faster. [DOC]
  2. **DEEP / mainline R&D:** extend the Mesa etnaviv 2D pipe into a usable
     blit/CSC/rotate helper and call it from our own GStreamer/compositor glue.
     High effort, largely unproven for rotated compositing; the 2D pipe's
     documented scope is YUV *import*, not rotation+blend. [INFER]

> **[VERIFY] source-agents:** (a) does our Mesa build compile the etnaviv **2D
> pipe** (look for the 2D pipe/`etna_2d`/blit-via-2D paths and whether
> `ETNA_MESA_DEBUG`/2D is reachable)? (b) does etnaviv expose the GC520 as a
> usable pipe or is it bound-but-idle? (c) is there any `/dev/dri/renderD*`
> second node for the 2D core?

**Bottom line for the coordinator:** the GC520 is genuinely a separate 2D
BitBlt/stretch/rotate/CSC/blend engine, but on mainline it is effectively
**dark silicon for compositing**. Reaching it is a deliberate stack decision,
and even then G2D may not beat GL. Recommend treating §5 (display-plane
compositing) and §1-TL;DR item 1-4 as the primary mainline levers, and the GC520
G2D path as a scoped **spike/experiment** rather than the main plan.

---

## 3. VPU (Hantro G1/G2) — HEVC vs H.264 and zero-copy import

**Finding: HEVC (G2) is NOT a reliable DDR-bandwidth win over H.264 (G1) at equal
quality. Do not switch codecs expecting a bandwidth drop.** [DOC]

- Hantro **G1** decodes H.264/VP8; **G2** decodes HEVC/VP9 — both **decode-only**.
  i.MX8MM Hantro enablement landed upstream around late-2021 (Collabora added G2
  HEVC; the Mini needed its own compatible string due to different power-domain
  handling vs i.MX8MQ). [DOC]
- Bandwidth reality: HEVC's motion-compensation uses an **8-tap** luma filter vs
  H.264's 6-tap, which **raises per-fetch reference-frame read bandwidth**
  (patent arithmetic: up to ~50% higher for 4×4 blocks, ~2% for 8×8 bi-pred).
  HEVC's better coding efficiency (~2× at equal subjective quality) lowers the
  **bitstream read** and the **network/storage** bytes, but the dominant DDR
  traffic in decode is **full-resolution reference-frame writes + MC reads**,
  which are not reduced (and MC reads can rise). Net effect at equal quality is
  **workload-dependent, not a guaranteed reduction**. [DOC]
- **Practical guidance:** choose the codec for *content/storage/quality*, not to
  save DDR. The real decode-side bandwidth lever is **fewer reference frames /
  simpler GOP / lower resolution source**, and above all **not re-reading the
  decoded frame more than once** (zero-copy, below).

### Zero-copy VPU→GPU (this is the lever that matters)

- Decoder output is **NV12**, and on Vivante/VSI silicon the VPU output can be
  **tiled** with a layout NXP documents as "identical to `VIVANTE_TILED`." A
  family of Vivante DRM format modifiers exists (4×4 tiled, 64×64 super-tiled,
  split-tiled, compressed super-tiled) — note the upstreamed `drm_fourcc.h`
  Vivante modifiers vs NXP/VSI vendor-fork modifier IDs differ, so **modifier
  negotiation is the fragile part**. [DOC]
- etnaviv **can import NV12** (reported working with `VIVANTE_TILED` + a second
  modifier) but **only as an *external-only* texture** (sampleable, not
  renderable). That is exactly the right shape for "sample video as a GLES
  external texture and composite it" — i.e. our current path. [DOC]
- **This is already near-optimal on mainline:** VPU → dmabuf (NV12, tiled) →
  `EGL_EXT_image_dma_buf_import` → GLES2 external sampler → Weston GL-renderer
  composite. No CPU copy, CSC done in the sampler/shader. The existing
  30fps/0-drop single-NV12 result confirms this chain works. [INFER consistent
  with DOC]

> **[VERIFY] source-agents / on-device:** (a) confirm our GStreamer→Wayland path
> actually hands a **dmabuf** (not a CPU copy) — check for `v4l2...dec` +
> `waylandsink`/`glupload` dmabuf, and that the imported modifier is the
> **tiled** one, not LINEAR (a LINEAR fallback means a detile copy is happening);
> (b) confirm the format-modifier intersection between the VPU, etnaviv, and the
> scanout plane is non-empty (if empty, a copy fallback is inserted).

---

## 4. DDR / NoC bus-frequency scaling on mainline i.MX8MM

**Finding: on a pure mainline kernel the i.MX8M DDR devfreq driver typically
*fails to probe* (it needs NXP TF-A SMC features), so DDR usually sits at its
boot OPP — but the NoC/interconnect governor can still scale buses down and
starve the display. Pin everything to max for a wall-powered mirror.** [DOC/INFER]

- Upstream DDR scaling is `drivers/devfreq/imx8m-ddrc.c` + the i.MX interconnect
  driver. **Actual frequency switching happens in TF-A/ATF**, and the kernel
  driver just wraps SMC calls. Reviewers noted it **"will cleanly fail to probe
  on mainline"** because it depends on NXP-branch TF-A features. NXP's own BSP
  uses a private `busfreq` driver instead. [DOC]
- The series author explicitly warned that **"scaling buses can cause problems
  for devices with real-time bandwidth requirements such as display,"** and the
  intended mitigation is `DEV_PM_QOS_MIN_FREQUENCY` on devfreq. This is precisely
  our risk: a governor dropping NoC/DDR mid-video → scanout underflow / dropped
  frames. [DOC]

**Actions (all FREE, runtime/config):**
- Treat the mirror as mains-powered: **do not optimize for low power on the DDR
  path.** Set any present DDR/NoC devfreq governor to `performance`, or raise the
  QoS min-frequency, so DDR/NoC stay at max OPP under A/V load.
- If our TF-A is the mainline/non-NXP variant and the ddrc devfreq driver didn't
  probe, DDR is already pinned at boot speed — **verify that boot speed is the
  max LPDDR4 OPP** (a conservative u-boot/TF-A DDR timing would silently cap us).

> **[VERIFY] source-agents / on-device:** (a) is `imx8m-ddrc` devfreq present &
> probed, and which TF-A are we on (mainline vs NXP)? (b) read
> `/sys/class/devfreq/*/governor` and `cur_freq`; confirm DDR + NoC stay at max
> during video; (c) confirm the TF-A/u-boot DDR init programs the top LPDDR4 OPP
> (datasheet supports LPDDR4 up to ~3000–3200 MT/s on a 32-bit bus ≈ ~12–12.8
> GB/s theoretical; realistic usable ~60–70% of that — **the number to measure**).

---

## 5. Display (LCDIF/mxsfb) — overlay-plane compositing + refresh trade-off

**Finding: the LCDIF can carry two layers (primary + overlay) with alpha
blending, which would let the display controller composite the UI over video with
zero GPU cost — but (a) both planes are LINEAR, (b) the mainline mxsfb overlay +
YUV support for the *Mini* is weak/unconfirmed, and (c) the display controller
CANNOT rotate, which is fatal for our portrait requirement.** [DOC/VERIFY]

- Datasheet: **"LCDIF … supports up to 2 overlay layers"**, up to 1080p60. NXP's
  downstream BSP has demonstrated the **eLCDIF AS (overlay) plane alpha-blended
  over the primary framebuffer**. So hardware 2-layer alpha composite exists.
  [DOC]
- Mainline mxsfb (`drivers/gpu/drm/mxsfb/`): YUV-on-plane and CSC work
  (`drm: lcdif: Improve YUV support`, Laurent Pinchart 2022) was targeted at the
  **i.MX8M *Plus* LCDIFv3**, *not* the Mini's older LCDIF — so YUV on the Mini's
  overlay is **unconfirmed upstream**. Both planes are LINEAR (no tiled/compressed
  scanout, no FBC on the Mini's LCDIF). [DOC/VERIFY]
- **Rotation: the display controller has none.** NXP states LCDIF "supports only
  overlay, not rotation," and mainline mxsfb exposes no per-plane rotate
  property. Our panel is physically landscape, used portrait, so **every frame
  needs a 90° rotation** — the display block cannot provide it. [DOC]

**What this means for the "HW-composited UI over video" idea (TL;DR item 5):**
- If the UI and video could both be scanned out un-rotated, the LCDIF could alpha
  blend them for free. But the mandatory 90° rotation has to happen *before*
  scanout, by the GC600 (GL) or GC520 (G2D, vendor stack). Once you're rotating
  in the GPU anyway, you can also composite there, which weakens the case for the
  overlay plane. [INFER]
- The realistic mainline win: **render the already-rotated UI to an ARGB buffer
  and the already-rotated video to an NV12/RGB buffer, and put them on the two
  LCDIF planes** so the display does the *blend* even if the GPU did the rotate.
  Whether the Mini's mainline overlay plane accepts NV12/ARGB + alpha is the open
  question. [VERIFY]

**Refresh-rate lever (FREE–CHEAP, high value):**
- Scanout is the biggest steady DDR consumer. Arithmetic: a 1080p 32-bpp frame is
  1920×1080×4 ≈ **8.3 MB**; at 60 Hz one plane reads ≈ **498 MB/s**, two planes
  ≈ **~1 GB/s**, *continuously, even on a static mirror*. Dropping to **30 Hz
  halves** it; 40 Hz cuts it a third. For a mirror whose UI is mostly static and
  whose ambient video is calm, **30–40 Hz is a large, nearly-free bandwidth and
  power win** and visually fine. [INFER — arithmetic]
- Caveat: the panel path is **DSI (samsung-dsim) → sn65dsi83 → LVDS**, single
  mode 60 Hz. A reduced-refresh mode needs a custom panel timing/mode, and **LVDS
  panels often have a minimum refresh** below which they flicker or blank — must
  be validated on the actual panel. [VERIFY on-device]

> **[VERIFY] source-agents / on-device:** (a) does mainline mxsfb on *our* Mini DT
> expose a second (overlay/AS) plane via `modetest`, and what formats
> (ARGB8888? NV12?) + does it advertise alpha blend? (b) can the sn65dsi83 +
> panel accept a 30–40 Hz mode (try a modeline; watch for LVDS min-refresh
> blanking)? (c) confirm no per-plane ROTATE property exists (expected: none).

---

## 6. Rotation — who should do the mandatory 90° (portrait)

Because there is **no PXP** (§1) and the **LCDIF cannot rotate** (§5), the
per-frame 90° rotation must come from a GPU: [DOC]

| Rotator | Available on mainline? | Notes |
|---|---|---|
| **GC600 (GL-renderer, current)** | **Yes** | Rotation via texture sampling in the GL composite pass. Works today. Costs GC600 cycles + an extra full-frame read/write of DDR. This is the pragmatic default. |
| **GC520 2D core (G2D destination-rotate)** | **No** (vendor stack only) | NXP confirms the 2D core does 1920×1080 frame rotation in hardware, but only via galcore/libg2d — see §2. Not reachable from mainline etnaviv without the BSP fork. |
| **PXP** | **N/A** | Does not exist on this SoC. |
| **Display controller / DSI bridge / panel** | **No** | LCDIF, samsung-dsim, sn65dsi83 none rotate. |

**Recommendation:** keep rotation in the **GC600 GL pass** (current approach) as
the mainline default. Fold rotation into the *same* GL pass that composites the
translucent UI over the video so rotation costs no extra pass — do **not** rotate
in one pass and composite in another (that doubles the full-frame DDR traffic,
which is exactly the ceiling). The only way to move rotation off the GC600 is the
GC520/G2D vendor-stack fork (§2), which should be a scoped spike, not the plan.

> **[VERIFY] source-agents:** confirm our Weston/Qt rotation is done as a single
> composite+rotate GL pass (one read, one write per frame), not as a separate
> pre-rotate buffer + second composite.

---

## 7. The bar to beat — the original Lululemon Mirror

**Finding: the shipped Lululemon/Studio Mirror is NOT an i.MX8M Mini. The torn-down
unit is a Qualcomm Snapdragon 410E (APQ8016E) Android device. The comparison is
cross-architecture.** [DOC]

From a published teardown of a (discontinued) Mirror:
- **SoC:** Qualcomm **Snapdragon 410E / APQ8016E**, 4× Cortex-A53 @ up to 1.2 GHz.
- **GPU:** Adreno 306 (teardown didn't name it, but APQ8016E = **Adreno 306,
  OpenGL ES 3.0**, per Qualcomm). [DOC]
- **VPU:** Snapdragon 410 video core decodes **H.264/MPEG4/MPEG2/VC1** (that era
  of Venus has **no HEVC/VP9**). [DOC]
- **RAM/storage:** a Micron MCP (teardown infers LPDDR2/3 + eMMC; unconfirmed).
- **OS:** Android (version not stated).
- **Panel:** Samsung **LTI400HN01, 40" 1920×1080**, mounted portrait (full-length
  mirror) — so **the original also had to rotate to portrait**.
- Audio: TI TPA3116D2 amp; mic array CX20921; camera OV5640 (1080p30).

**What that implies about the bar (mix of [DOC] and [INFER]):**
- Qualcomm's Android display stack (MDP/MDSS + Hardware Composer) does
  **hardware overlay compositing, scaling, CSC, and rotation** on the display
  pipeline — the **MDP rotator** gives portrait rotation essentially for free,
  and HWC assigns video to an overlay plane. So the original got smooth
  video-under-UI **without** burning its (modest) Adreno 306 on composite/rotate.
  This is exactly the capability our mainline i.MX8MM LCDIF **lacks** (§5/§6). [INFER]
- **Where we lose:** we must rotate + composite on the GC600 (weaker 3D core than
  Adreno 306, and GLES2 vs GLES3), with no free display-rotator. Rotation is our
  single biggest structural disadvantage vs the original.
- **Where we win:** our VPU decodes **HEVC/VP9 up to 1080p60**; the original
  can't. We can ship higher-efficiency ambient video, and our panel feed path is
  modern. Memory is newer (LPDDR4 vs likely LPDDR2/3).
- **The realistic "beat it" target:** match the original's *smooth portrait
  video-under-translucent-UI at ≥30 fps with zero drops* — which we already do
  for a single NV12 video — and exceed it on **codec efficiency** and **UI
  richness that avoids per-frame full-screen GPU effects** (no real-time blur).
  Beating it on raw composite throughput is unlikely given the rotator gap; beat
  it on *content quality and smart-features*, not on GPU muscle.

> **[VERIFY]:** the teardown is one unit/revision. If our chassis is a
> *different* hardware revision that genuinely uses an i.MX8MM, the original board
> is a different target — our own board bringup is the ground truth there, not
> this teardown. The teardown is solid evidence for *a* shipped Mirror, labeled
> [DOC]; treat "the original is Snapdragon" as revision-specific.

---

## 8. Other outside-the-box A/V levers

- **Framebuffer compression / tiled scanout: not available on the Mini's LCDIF.**
  Vivante has tiled + **compressed super-tiled** modifiers, and the GPU renders
  tiled internally, but the LCDIF scans out **LINEAR only** — so a
  tiled→linear **resolve** is paid before scanout. No DCSS/DPR (the i.MX8MQ/8MP
  decompression-and-fetch hardware) on the Mini. Don't expect scanout-side FBC.
  [DOC/INFER]
- **Zero-copy dmabuf chain (the real win):** VPU→GPU→display with **one**
  allocation and matching **format modifiers** end-to-end, so no detile/copy
  anywhere. The fragile link is modifier negotiation (vendor VSI vs upstream
  Vivante modifier IDs, §3). If any stage forces LINEAR, a hidden copy appears
  and burns the ceiling. **Audit the whole chain's modifiers.** [DOC]
- **etnaviv YUV EGL import:** import NV12 as an **external-only** GLES texture
  (`EGL_EXT_image_dma_buf_import`) and do CSC in the sampler — avoids a separate
  CSC pass. Already the right pattern; just confirm we're on the tiled modifier.
  [DOC]
- **GStreamer pipeline tuning (CHEAP):** use the V4L2 M2M stateful decoder
  (`v4l2...dec`) with dmabuf output, a `waylandsink`/`glimagesink` that accepts
  dmabuf, **no `videoconvert`** (software) and **no CPU `videoscale`** in the hot
  path; pre-scale/letterbox once. Cap the ambient video at the panel's chosen
  refresh (e.g. 30 fps if panel runs 30 Hz) so decode and scanout cadence match.
  [INFER]
- **Qt Quick (CHEAP/FREE):** use the Wayland/EGLFS path so Qt's scene composites
  into the same GL pass; keep the UI as **flat translucent layers with cached
  (non-animated) content**, avoid per-frame `ShaderEffect`/blur/`layer.enabled`
  full-screen effects (these are what pushed blur to 12 fps). Let the compositor
  blend, not a full-screen fragment shader. [INFER — consistent with the 12fps
  blur datapoint]
- **Cache/prefetch:** the Mini has no DPR/prefetch-resolve unit (that's 8MQ/8MP).
  The lever here is purely "touch each pixel the fewest times" — minimize passes.
  [INFER]

---

## 9. What the local source-agents / on-device tests should verify

Ordered by leverage:

1. **DDR/NoC frequency under load** — governor, `cur_freq`, whether DDR is at the
   top LPDDR4 OPP, and whether anything scales it down during video. (§4) **FREE
   fix if wrong.**
2. **The dmabuf/modifier chain** VPU→etnaviv→scanout: is it truly zero-copy and on
   the **tiled** modifier, or is a LINEAR fallback inserting a detile copy? (§3/§8)
3. **No PXP** negative confirmation; **GC520 bound-but-idle** confirmation; whether
   Mesa compiles/exposes the etnaviv **2D pipe** at all. (§1/§2)
4. **LCDIF overlay plane** via `modetest`: second plane? formats (ARGB/NV12)? alpha
   blend? per-plane rotate (expected none)? (§5)
5. **Panel reduced-refresh** feasibility (30–40 Hz modeline through sn65dsi83; watch
   LVDS min-refresh). (§5)
6. **Rotation is a single composite+rotate GL pass**, not two passes. (§6)
7. Measured **usable DDR bandwidth** (e.g. a bandwidth microbench) to put a real
   number on the ceiling the whole design is fighting. (§4)

---

## Sources

PXP / mainline driver & binding:
- https://codebrowser.dev/linux/linux/drivers/media/platform/nxp/imx-pxp.c.html
- https://www.kernel.org/doc/Documentation/devicetree/bindings/media/fsl%2Cimx6ull-pxp.yaml
- https://lore.kernel.org/20211106183802.893285-1-aford173@gmail.com/ (imx8mm VPU/SoC context)

GPU / 2D core (GC320 / GC520 / GCNanoUltra) & G2D:
- https://lists.infradead.org/pipermail/linux-arm-kernel/2021-July/671574.html (DT GPU nodes; etnaviv reports GC600 + GC520)
- https://www.nxp.com/docs/en/user-guide/i.MX_Graphics_User's_Guide_Linux.pdf (G2D API: blit/blend/rotate/CSC/NV12)
- https://community.nxp.com/t5/i-MX-Processors/2D-GPU-GC520L/td-p/1052758
- https://github.com/laanwj/etna_viv/blob/master/doc/2d.md (2D core capabilities)
- https://gitlab.collabora.com/spurv/mesa/-/commits/master (Mesa etnaviv "2D pipe" for YUV import)
- https://lists.freedesktop.org/archives/etnaviv/2019-April/002474.html (etnaviv vs galcore mutual exclusion)
- https://community.nxp.com/t5/i-MX-Processors/IMX6D-Unable-to-load-galcore-module-with-NXP-Linux-Kernel-4-14/m-p/968063 (galcore out-of-tree, taints kernel)
- https://phoronix.com/news/etnaviv-ppu-flop-reset (etnaviv/galcore relationship, 2026)

Weston g2d-renderer / imxvideoconvert_g2d (G2D not automatically faster):
- https://community.nxp.com/t5/i-MX-Graphics/i-MX8QM-Weston-g2d-renderer-video-cannot-reach-30-fps-when/m-p/1517034
- https://community.toradex.com/t/i-mx8qm-weston-g2d-renderer-has-lower-performance-than-gl-renderer/17617
- https://community.nxp.com/t5/i-MX-Processors/Scale-and-change-format-in-one-call-g2d/m-p/2063614 (g2d scale+CSC, yuv_test sample)
- https://github.com/nxp-imx/g2d-samples/tree/imx_2.1/yuv_test

VPU (Hantro G1/G2), HEVC vs H.264 bandwidth, modifiers/zero-copy:
- https://www.collabora.com/news-and-blog/blog/2021/02/17/adding-hevc-support-for-imx-8m/
- https://dspace.mit.edu/bitstream/1721.1/100391/1/hardware.pdf (HEVC MC/DDR cost)
- https://image-ppubs.uspto.gov/dirsearch-public/print/downloadPdf/9591312 (HEVC vs H.264 MC bandwidth arithmetic)
- https://koreascience.or.kr/article/JAKO201416760764451.pdf (HEVC ~2× efficiency, UHD bandwidth demand)
- https://lists.openwall.net/linux-kernel/2024/11/11/89 (Verisilicon/VSI framebuffer modifier; G2 tiling ~ VIVANTE_TILED; etnaviv NV12 external-only import)
- https://coral.googlesource.com/libdrm-imx/+/refs/heads/alpha/include/drm/drm_fourcc_imx.h (Vivante modifier family)
- https://docs.kernel.org/6.12/userspace-api/dma-buf-alloc-exchange.html (modifier intersection / copy fallback)

DDR / NoC devfreq / busfreq:
- https://lore.kernel.org/all/20191209011546.GQ3365@dragon/T/ (imx8m ddrc devfreq; switching in TF-A; fails to probe on mainline; display real-time QoS warning)
- https://lore.kernel.org/linux-arm-kernel/cover.1565633880.git.leonard.crestez@nxp.com/ (interconnect/busfreq; NXP private busfreq driver)

Display / mxsfb / LCDIF:
- https://lore.kernel.org/dri-devel/166435788604.2677993.6206910121555005606@Monstersaurus/T/ (lcdif YUV support — i.MX8MP LCDIFv3, not Mini)
- https://community.nxp.com/thread/511387 (eLCDIF AS overlay alpha blend over primary; AS-enable alignment pitfalls)
- https://community.nxp.com/t5/i-MX-Processors/IMX8MM-Display-output-rotation/m-p/909945 (LCDIF overlay only, no rotation)

i.MX8M Mini datasheet / block list (no PXP; GCNanoUltra + GC320; LCDIF 2 overlays; VPU HEVC/VP9):
- https://www.nxp.com/assets/block-diagram/en/i.MX8MMINI.pdf
- NXP i.MX8M Mini datasheet IMX8MMIEC (feature table: 3D GCNanoUltra GLES2/OpenVG1.1, 2D GC320, LCDIF up to 2 overlays 1080p60, VPU dec 1080p60 HEVC/H.264/VP9/VP8)
- https://freescale.com/docs/en/application-note/AN12296.pdf (i.MX8M migration: GC320 2D added, GCNanoUltra 3D)

Original Lululemon Mirror teardown + Snapdragon 410E/Adreno 306:
- https://website-projects.pages.dev/projects/lululemon-smart-mirror-p1 (teardown: APQ8016E, Android, LTI400HN01 40" 1080p, OV5640, TPA3116D2)
- https://www.qualcomm.com/products/application-processors/products/apq8016e (Adreno 306, OpenGL ES 3.0)
- https://www.qualcomm.com/content/dam/qcomm-martech/dm-assets/documents/snapdragon_product_brief_410.pdf (video codecs H.264/MPEG4/MPEG2/VC1)
