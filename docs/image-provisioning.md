# GPU-capable image and per-unit provisioning

The generic image contains the mandatory Weston/Mesa and Qt6 runtime, not unit-derived
amp/Wi-Fi/Bluetooth firmware or credentials. `image/build-image.sh` validates
installed target packages and staged components before creating the images.
It emits `image-gpu-packages.json`, `build-components.json`,
`artifact-manifest.json` and checksums. These record build inputs/files; they
do not certify live GPU rendering or byte-reproducibility across two builds.

The separate [on-mirror UI artifact contract](ui-image-integration.md) is wired
but explicitly unreleased: prerequisites are present, no app is fetched or
launched until a real pinned release is selected. QtMultimedia availability
does not by itself qualify the hardware-video path.

## Compositor and renderer gate

`lumenos-compositor.service` uses a local PAM/logind session as `mirror` on
tty2. The image reserves tty2 for this service; tty1 and serial remain diagnostic
consoles. Its narrowly scoped privileged pre/post helpers activate tty2/tty1.
The builder installs system overlay files with root ownership and checks that
the compositor helper/config/unit and their ancestors cannot be rewritten by
the unprivileged user; do not preserve checkout-user ownership when staging them.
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

The image also includes independent camera [light and motion publishers](camera-sensors.md).
Their enabled units are skipped by default behind prototype opt-in conditions;
no backlight/wake policy or acquisition/control qualification is implied.

### Validation on the Mirror

On 2026-12-05, Claude reported a successful on-device test of this unit, helper
and configuration (agent-mail `20261205T195653-5728d4d7`). The unit was staged
under `/run/systemd/system`; this was not a fresh image-build deployment.
`systemctl start` completed in about one second with Type=notify readiness.
The fresh record identified `Vivante GC600 rev 4653`, LCDIF at `/dev/dri/card1`,
etnaviv FDs, the current boot ID and mirror UID1000; `--health` passed.
The active local session was seat0/tty2. NetworkManager and SSH stayed up;
stopping the service restored tty1 and its getty. This qualifies that startup,
live-renderer/health and stop path on this unit. It does not qualify failure
injection on hardware, a fresh built image, clipping or playback throughput.
No application drew a surface during this test, as expected for the gate alone.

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

## Per-unit amp injection

The standalone host wrapper defaults to **dry-run**. An actual post-flash
filesystem injection now requires `--write` explicitly:

```sh
python3 scripts/amp/install-amp-firmware.py /dev/sdX --dry-run
sudo python3 scripts/amp/install-amp-firmware.py /dev/sdX --write
```

These are operator commands for a separately authorized, correctly selected
UMS disk after flashing; they are not automatically invoked by lemonshatter.
The script does not enter SDP, arm restore, rebind amps or play sound. It
requires the supported GPT roles and a clean, bounded `MIRRORROOT` filesystem.
A dirty filesystem is refused, not repaired. Do not run it concurrently with
another flasher, filesystem user or device operation.

The wrapper pins the reviewed extractor/profile/parser, copies those exact
bytes into a private host workspace and runs the extractor with isolated
Python. Only a committed `current` symlink to one contained generation counts
as success; orphan generations are ignored. The manifest must match the
invocation/capture identities, both source hashes and exact roles/addresses/
lengths. Every retained payload is compared with its recorded slice of the
captured kernel as well as its digest. Public identity strings alone do not
admit a changed payload: the candidate's full role records and committed path
must also match output captured directly from this pinned producer's pipe.
The reviewed extractor/profile/parser are unchanged.

For real block devices, held-fd generation/capacity checks and an advisory
whole-device lock accompany fail-closed local mount/swap/holder checks. The
mount receives the held target through its proc-fd path without pathname
canonicalization. This is a standalone mount-based provisioner, not the held
Install engine's complete USB-session or universal raw-writer exclusion model.

Writable mount intent is recorded **before** the mount attempt: journal or
metadata activity can precede the file copies. Both destinations are inspected
without following links; host preimages are saved and synced before replacing
either file. Merged `/lib -> usr/lib` is supported, other destination symlinks
are refused. File temps use exclusive creation, checked ownership/modes and
fsync. Two replacements are not an atomic pair publication. Any failure after
writable mount intent reports **INCOMPLETE** (exit3), keeps the private receipt
and preimages, and requires inspection/repair before reboot. No automatic
rollback or promise of untouched/silent media follows from a partial failure.

After checked sync/unmount, the wrapper mounts read-only with journal replay
disabled and compares the pair again, then checks unmount. Success records
`installed-files-verified`, not device-cache durability or acoustic qualification.
Injection changes the final userdata filesystem; the preceding flasher's raw
root-image hash no longer identifies that final filesystem state.

Exit1 means extractor unavailable before mutation; exit2 is preflight refusal;
neither means old amp files are absent. Exit0 with `verified-dry-run` performed
no target write. Private work is retained under the user's local state directory
for dry-runs or `/var/lib/lemonshatter/amp-provision` for writes; it contains
unit-derived data and must not be committed or shipped. `--events-json` emits
structured stage results for future orchestration. No real GUI command is wired
until the held integration is approved.
