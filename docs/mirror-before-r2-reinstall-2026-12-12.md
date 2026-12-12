# Mirror state before the r2 reinstall (2026-12-12)

What the hand-built Mirror (192.168.1.196) had that is not in the r2 image, where each piece is saved now, and what to redo after the reinstall.

## Where things are

| What | Where |
|---|---|
| UI code (news thumbnails, weather symbols, push/sources) | git `lumenos-gpu-work`, commit `53338bd` (not pushed, not merged to main) |
| Mirror files not in git | `/fast-pool/projects/lumenos-mirror-snapshots/mirror-uncommitted-20261212-154318/` (`files.tar.gz`, `files.list`, `README.txt`; owner-only because it holds the push token) |
| Ocean video: source, 60 fps loop (mp4 and Annex B), 720p30 loop | `lumenos/media/` (not in git; ~240 MB) |
| How the loops were made | `tools/media/ocean-loop-1080x1920-60.sh`, `tools/media/ocean-loop-720x1280-30.sh` (`script IN.MOV OUT.mp4`; make the `.h264` with `ffmpeg -i loop.mp4 -c copy -bsf:v h264_mp4toannexb loop.h264`) |
| GC520 plugin design and its review | `docs/lumenos-gc520-gstreamer-plugin.md`, `docs/lumenos-gc520-gstreamer-plugin-review-codex-mailbox-20261212.md` |
| Earlier code snapshot (2026-12-07) | `lumenos-mirror-snapshots/mirror-code-20261207-160143/` |

Restore one item: `tar -xzf files.tar.gz -C /tmp/restore etc/lumenos/sources.json` (paths are relative to `/`).

## In the snapshot

- `etc/lumenos/`:
  - `location.conf`, `sources.json` (news feeds, thumbnails on), `settings.json`, `dim.conf`;
  - `card-images/lbhs-sports.png`;
  - sensor enable markers;
  - `gc520/enable-player-prototype`;
  - `push-token` (secret).
- `etc/systemd/system/`:
  - `lumenos-kiosk.service`, the hand-built version that runs `launch-kiosk.sh` (differs from the repo);
  - `mirror-firstboot-optional.service`;
  - `lumenos-panel-test-candidate.service`.
- `run/`: today's temporary fixes.
  - The kiosk display drop-in plus `launch-kiosk-display.sh`. They were needed because the DRM card number swaps between boots.
  - The GC520 session receipt.
- `home/mirror/lumenos/`:
  - `launch-kiosk.sh`, `debug/`, `design/`, UI backups and logs (`httpd.log` excluded);
  - the live `cards.json` and `card-assets/`.
- `home/mirror/`: hand-written bench/demo scripts, plus the `cand-*`, `gc520-*` and `video-*` experiment result folders.

## After the r2 install

1. **Display card:** nothing to do. The image's `mirror-compositor` already selects the `32e00000.lcdif` device by path; the swap only bit the hand-built launcher.
2. **UI build:** check that the image's UI is commit `53338bd` or later. The image branch (`feat/gui-acceptance-packages`) was cut before card rotation `f09be9f` and these changes.
3. **Push, sources and weather services:** the image has no boot units for them. Start them again, as on the old unit, with `scripts/ui/mirror-ui.sh` (`push-on`, `sources FILE`, `location`). User units stop when nobody is logged in (linger off). Proper system units are an open task.
4. **Settings:** restore `location.conf` and `sources.json` from the snapshot. Make a new push token rather than reusing the old one.
5. **Video:** copy `media/lumenos-ocean-loop.h264` across. Run the GC520 0.1.0 player test on r2/CMA256 again (§6 step 1 of the plugin design note).
   - Needs Riley's OK: installing the prefix, the root enable marker and a session receipt with the live Weston PID and start ticks.
   - Today's result on the old unit: 1404/1404 presented, 21 missed vblanks, one CMA `-EBUSY`.
6. **Security check:** on the old unit `/etc` was `mirror:mirror 775`, which made the GC520 player refuse to run (fixed by hand to `root 755`). Check that r2 has `root 755`.

## Facts learned today, for reference

- The DRM card number (`card0` / `card1`) for LCDIF changes between boots. Always use `/dev/dri/by-path/platform-32e00000.lcdif-card`.
- **Decode:**
  - G1 H.264 zero-copy decode of 1080x1920 60/1 runs about 126 fps (B-frames, ~20 Mbit/s) and about 155 fps (no B-frames).
  - The Mesa 25 shm path manages only about 15 fps.
  - G2 decodes iPhone HEVC Main10 HLG but outputs NV15 4L4, which nothing downstream takes. Phone clips must be converted on import.
