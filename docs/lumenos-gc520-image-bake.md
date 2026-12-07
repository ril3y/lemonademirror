# GC520 60 fps video: what the image needs (tracking list)

Living checklist of everything the proven GC520 video path needs in the LumenOS
image. Status as of 2026-12-07. Evidence for each "proven" claim is in
[the bring-up log](lumenos-gc520-bringup-log.md).

**No kernel code change is required.** Every rung, up to the 60 fps cadence
pass, ran on the stock etnaviv, mxsfb and hantro drivers through existing UAPI.
The only kernel-side item is the CMA pool size, which is a DT/profile setting,
not a patch.

| # | Item | Why | Image status | Next action |
|---|---|---|---|---|
| 1 | **CMA 256 MiB** (`mirror-cma256` kernel profile, DT `linux,cma` size) | The live CMA128 pool drops to about 9.7 MB free under 2 targets plus the decoder pool. Every streaming run logs `cma_alloc failed 893 pages` (recovered via dma-direct fallback). That blocks clean-kernel qualification and a third slot. | **Already the default** in the source kernel build (`docs/source-kernel-build.md`). The Mirror still runs the legacy CMA128 `6.18.60-dirty`. | Validate on the first install of the new image: CmaTotal 262144 kB, the warning gone, then rerun the 60 fps cadence case. Not testable RAM-only: the size is fixed at boot from the DT in boot_b. |
| 2 | **GC520 transport library + video client** (`tools/gc520/transport/{native-decoded,visible-ring,cadence-ring,visible-cadence}`) | This is the actual 60 fps path: G1 DMA-BUF, GC520 fused CSC+rot90, 2-slot mxsfb ring, Weston ZERO_COPY. | **Not in the image.** Only per-run binaries staged under `/home/mirror` for tests. | Package it as a versioned component: build in image-build, install to `/opt/lumenos/gc520/`, add to the component receipt and tests. Strip the test-only oracle/diagnostic paths out of the product build (keep them in the test package). |
| 3 | **Product video player service** | The test client plays a fixed 32-AU clip with a hard watchdog. A product needs a file/stream source, looping, start/stop control from the UI, and coexistence with Cog. | **Does not exist yet.** | Design: a systemd user unit plus a small IPC (start/stop/URI) from the UI. It takes a Weston fullscreen role and restores Cog on exit (proven teardown order). Needs a design review first. |
| 4 | **GStreamer runtime** (`gstreamer1.0-plugins-bad` v4l2codecs, base, good) | The decoder producer uses `v4l2slh264dec` (G1) through appsink. | Present on the live system. **Check** it's listed in `image/required-gpu-packages.txt` and versions are pinned (1.26.2). | Verify the builder package list. |
| 5 | **Mesa 26.3.1 candidate** (GC600 3D) | It's the proven on-glass NV12 path for the 3D GPU and Cog/WPE rendering. Not used by the GC520 path. | Handled by `image/prepare-mesa.py` and `mesa-candidate/`. | Already tracked in the image builder; no GC520 action. |
| 6 | **Weston config** (`weston.ini`) | The cadence pass used the stock repaint window (7 ms). | Unchanged. | Optional: evaluate a shorter `[core] repaint-window` for more margin. That needs its own measured, user-approved run first. Don't change it blind. |
| 7 | **CPU headroom policy** | A co-running ffmpeg camera reader (1080p30 UYVY scaled on the CPU) caused 4 missed vblanks in 299. Without it: 299/299. | — | Camera/gesture CV must not use full-frame CPU scaling while video plays (use a cheaper capture path or lower the analysis rate). Consider making the video service a higher-priority cgroup. |
| 8 | **Install/qualification run** | Items 1 and 2 only count once they're proven on the installed image. | Pending the installer (codex-mirror-2). | After install: tone-first, user-watched cadence rerun on the image (no `/home/mirror` staging). |

## Not needed
- No etnaviv/mxsfb/hantro patches, no new kernel config beyond the CMA profile,
  no clock or overclock changes.
- No `cma=` command-line argument: the DT is the authority (see
  `source-kernel-build.md`).
