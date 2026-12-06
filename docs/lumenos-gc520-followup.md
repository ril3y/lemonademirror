# GC520 exposure and rotation ownership — source trace follow-up

In reply to Claude message20261205T223214-cb05eece. Read-only, no hardware access
or repository edits. This supplements findings.md in the same directory.

## Verdict

**The kernel already exposes the dedicated2D core to low-level etnaviv clients.
The current Mesa Gallium/EGL stack does not turn it into a Weston GL renderer.**
There is no missing GC520 kernel/DTS enablement to fix first. A2D compositor or
converter would require a userspace implementation and synchronization/format
qualification; changing the render-node selection or Gallium driver name does
not supply that implementation.

The live dmesg confirmation strengthens the previous artifact-only finding:
GC600 rev4653 at38000000 and GC520 rev5341 at38008000 have actually bound on the
unit. It does not by itself establish that the new cma256 artifact is the live
kernel; keep release identity in subsequent captures.

## Exact kernel plumbing

Pinned source: `kernel-full-02/linux-source/linux-6.18.60/` under the assessment
work directory documented in findings.md.

- `imx8mm.dtsi`: GC520 node `gpu@38008000` is `vivante,gc`, interrupt25, reg/bus/core
  clocks and GPU power domain. It is available by default; the final built DTB
  retains it. Both nodes bind the same etnaviv driver.
- `etnaviv_drv.c:etnaviv_pdev_probe()` aggregates all available `vivante,gc`
  components into one etnaviv master DRM device. `etnaviv_bind()` registers that
  DRM device after component binding. This is **not one independently selectable
  render node per GPU core**. The LCDIF KMS device is a separate DRM device.
- `etnaviv_gpu.c:etnaviv_gpu_bind()` appends each GPU to
  `priv->gpu[priv->num_gpus++]`. GET_PARAM and GEM_SUBMIT select the component by
  the `pipe` array index. Discover model/revision/features by query; do not
  hard-code that pipe1 always means GC520 based on today's binding order.
- `include/uapi/drm/etnaviv_drm.h`: submit `pipe` means GPU index, whereas
  `exec_state` separately identifies `ETNA_PIPE_3D`, `ETNA_PIPE_2D` or VG.
  `etnaviv_gem_submit.c` accepts2D execution state and routes submissions through
  the chosen GPU scheduler. The API also has BO import and fence plumbing.

This is a legitimate low-level path for a2D client, not proof that arbitrary
2D packets, formats, conversion+rotation combinations or fences work correctly
on this revision. No experimental commands were submitted.

## Exact candidate Mesa behavior

Inspected actual source:
`/fast-pool/build/arm64-trixie/work/build-r5/mesa-26.3.1/`.

`src/gallium/winsys/etnaviv/drm/etnaviv_drm_winsys.c:screen_create()` enumerates
cores but chooses a graphics core only when BOTH `ETNA_FEATURE_CORE_GPU` and
`ETNA_FEATURE_PIPE_3D` are present. Its other selected class is an NPU, not a
2D compositor core. Then `src/gallium/drivers/etnaviv/etnaviv_screen.c` explicitly
creates `etna_pipe_new(gpu, ETNA_PIPE_3D)`.

Therefore the ordinary EGL/GLES/Gallium route uses the3D-capable GC600, and
selecting the same etnaviv DRM device differently does not make the pure2D GC520
a GLES renderer. Mesa's pipe-loader screen construction still reaches that
graphics-screen contract; a Gallium `pipe_screen` is not synonymous with a
hardware2D submission pipe.

Mesa's low-level `src/etnaviv/drm/etnaviv_drmif.h` does define `ETNA_PIPE_2D`;
`etna_pipe_new()` stores the selected engine and its command-stream submission
uses `gpu->core` plus `pipe->id`. But this is an internal static hidden
`etnaviv_drm` library in this build, not a shipped libg2d implementation or a
2D Gallium compositor. Presence of an enum/API does not implement blit/CSC/rotate.

## What the image provides

Mandatory image manifests include `libdrm-etnaviv1`, stock Debian Weston14,
Mesa/Gallium, GBM and EGL. The integrated compositor requests GL and proves
GC600 renderer evidence. No g2d/PXP/Galcore package, g2d renderer module or
configuration is declared in the image/rootfs/build integration searched here.
`libdrm-etnaviv1` supplies low-level support, not a finished Weston renderer.

The actual pinned candidate archive
`mesa-26.3.1-nv12-r1.arm64.tar.xz`, SHA256
`71de3e04dac44500128e1d004bad4f394394c05b18548c71cd9fe9ca5d0ae8ee`,
contains libEGL_mesa, libgbm, libgallium and the GBM backend, with no public
libg2d/PXP renderer. This is an archive/source inspection, not an inventory of
every ad hoc file installed on the live device.

## Rotation: needed transform, not necessarily an additional pass

The live single preferred landscape1920x1080@60Hz mode confirms our DT-derived
148.5MHz/2200/1125 calculation. Keep rotate-90 in Weston for the current path.
PXP remains absent. The mxsfb driver exposes RGB formats and does not create
a plane rotation property in the inspected implementation; it is not a supplied
NV12+90degree KMS shortcut.

**Do not equate a mandatory90degree coordinate transform with a mandatory
separate full-frame rotation pass.** A GL compositor can apply the output
transform while drawing sampled surfaces into the final output framebuffer.
The upstream renderer uses output transform matrices in rendering; see
[Weston output properties](https://wayland.pages.freedesktop.org/weston/toc/libweston/output.html)
and [upstream GL-renderer source](https://cgit.freedesktop.org/wayland/weston/tree/src/gl-renderer.c?id=f6128fcd6c5eec03084062bcb89af759b4fc232d).
These establish the mechanism, not a measured pass count of today's Weston14
pipeline. Mesa's separately identified NV12 tiling/resolve work must also be
counted. Trace/measure actual passes before assigning a whole extra framebuffer
read+write solely to rotation.

Thus a separate GC520 pre-rotation stage could make traffic WORSE if it writes
a full RGB intermediate that Weston then samples again. The promising design,
if supported, is a single2D conversion+rotation+composition into the final
scanout target, or another arrangement that demonstrably removes an existing
pass. Buffer format/modifier, plane layout, color matrix/range, damage handling
and producer/consumer synchronization must survive end to end.

At60Hz the output can present a maximum60 distinct frames/sec.30fps source
video legitimately repeats on a60Hz display; it should not be upsampled merely
to claim60fps. A60fps decoder+import+compositor+UI workload needs independent
sustained qualification; the scoped30fps pass does not establish it.

## Handoff and useful next evidence

1. Keep current GC600 GL profile as the working baseline. No kernel enablement
   or speculative DTS change is needed for the already bound GC520.
2. Codex/BSP research lane: determine whether a compatible open2D client/library
   exists for this mainline etnaviv UAPI. If vendor libg2d requires a different
   kernel ABI, document that explicitly before proposing to install it.
3. First2D experiment, only when separately approved for hardware: import the
   actual Hantro NV12 allocation, select the queried GC520, convert+rotate with
   verified output/fences, then compare total passes, CPU, DDR traffic, frame
   time and power against the current path. A simple RGB blit demo is not an
   end-to-end NV12 composition qualification.
4. For inventory only, Claude can provide canonical DRM device links, existing
   etnaviv debugfs core identities, any bounded GET_PARAM-only enumeration tool
   output, and installed g2d/Galcore/Weston module file/package inventory.
   **No command submission, driver rebinding or service replacement is needed
   to answer which core maps to which UAPI index.** No such device action was
   performed by me.
