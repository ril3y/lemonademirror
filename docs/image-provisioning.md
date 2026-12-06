# GPU-capable image and per-unit provisioning

The generic image contains the mandatory Weston/Mesa runtime, not unit-derived
amp/Wi-Fi/Bluetooth firmware or credentials. `image/build-image.sh` validates
installed target packages and staged components before creating the images.
It emits `image-gpu-packages.json`, `build-components.json`,
`artifact-manifest.json` and checksums. These record build inputs/files; they
do not certify live GPU rendering or byte-reproducibility across two builds.

## Compositor and renderer gate

`lumenos-compositor.service` uses a local PAM/logind session as `mirror` on
tty2. The image reserves tty2 for this service; tty1 and serial remain diagnostic
consoles. Its narrowly scoped privileged pre/post helpers activate tty2/tty1.
The unit has no networking/SSH/critical-firstboot dependency and never restarts
automatically. A failed graphical launch must not withhold network access.

The launcher resolves the `32e00000.lcdif` platform device and connected LVDS-1
connector rather than assuming a DRM card number. Weston runs with explicit
DRM/GL/kiosk configuration and the confirmed `rotate-90`, current mode, scale1.
Clients submit unrotated surfaces. This does not correct the pending panel-edge
clipping or promise a particular framebuffer modifier/pitch.

Within 25 seconds the launcher requires all of:

- Its own child is alive, with a new process-specific log and socket.
- That log identifies the GL renderer as Vivante/etnaviv GC600; software
  rendering and ambiguous/missing identities are rejected.
- The child holds both the selected LCDIF device and an etnaviv DRM device.
- LVDS-1 is enabled and the PAM session is the active local tty2/seat0 session.

Only then does the launcher notify systemd of readiness. A later software
fallback or compositor exit invalidates readiness. A startup timeout kills the
child; the service's stop hook returns to tty1. This cannot recover a kernel/GPU
hang or establish video throughput, DMA-BUF import or absence of hidden copies.
The player is not implemented or automatically launched by this service.

While active, `/run/lumenos-compositor/status.json` records the current boot,
run ID, process start time and device evidence. `mirror-compositor --health`
rechecks the current process and open devices; an old JSON file alone is not a
health result. Runtime receipts are diagnostic, not an authorization boundary.

### Validation on the Mirror

The source/offline tests exercise discovery, renderer classification, session
refusal, timeout and process-exit paths. They do not qualify PAM/VT/DRM behavior
on the board. Before starting the graphical service on an authorized test unit:

1. Verify installed package versions/files, `weston --version`, the installed
   config/helper/unit hashes, and `systemd-analyze verify` for the actual unit.
2. Keep working SSH and tty1/serial diagnostics. Starting this service selects
   tty2 and takes the panel; stopping it should return to tty1.
3. Check `systemctl status lumenos-compositor`, the fresh launcher log/status,
   active tty2/seat0, enabled LVDS-1 and actual Weston renderer/open device FDs.
   Run `mirror-compositor --health` while it is alive.
4. Confirm a missing device, software-renderer fixture or bounded startup
   failure yields failed/not-ready and restores diagnostics, without a restart
   loop or changing NetworkManager/SSH. Do not force a software renderer on a
   production session merely to test the parser; offline fixtures cover that.
5. Check the labelled orientation/edge pattern separately. Clipping calibration
   and smooth playback remain independent qualification work.

No build, image deployment or on-device service start is implied by an offline
commit. Real lemonshatter command wiring remains outside these image scripts
until its held Install engine changes are approved.
