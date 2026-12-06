# Managed graphics and dim image integration

The generic image includes the reviewed Mesa26.3.1 NV12 bundle under
`/opt/lumenos/mesa/26.3.1-nv12-r1`. It preserves Debian system Mesa/GLVND and
defaults `/etc/lumenos/graphics-profile` to `stock`. The candidate's original
prefix passed a scoped display-runtime test; relocation and the new image have
not yet been tested on the unit. No global loader/vendor configuration changes
are made. Ordinary applications outside the managed session retain distro Mesa.

## Inputs and build records

`build/locks/mesa.json` pins archive bytes3853576 and SHA256
`71de3e04dac44500128e1d004bad4f394394c05b18548c71cd9fe9ca5d0ae8ee`, source/patch
identity and license texts. `mesa-candidate/` is the separately maintained source
recipe; a rebuilt archive must match the pin or receive a new reviewed identity.
Never substitute the newest archive from a cache or a floating build.

Builds default to the exact clone-reachable archive committed at
`mesa-candidate/prebuilt/mesa-26.3.1-nv12-r1.arm64.tar.xz`. No release-host setup
or extra environment variable is required for this Mesa input. An explicit
external override remains available:

```
LUMENOS_MESA_ARCHIVE=/absolute/path/mesa-26.3.1-nv12-r1.arm64.tar.xz make image
```

The container wrapper bind-mounts an external override read-only; the default
already comes from the checkout. Direct image builds also accept
`--mesa-archive PATH`. Keep the input outside the image work directory,
which is recreated. Missing/bad input fails before debootstrap (and before kernel
compilation through the system entrypoint); it never silently omits the candidate
or falls back to an unpinned download. Missing/corrupt checkout data is an error,
not a reason to search for another blob. No CI/image job was dispatched.

The offline installer verifies the archive pin, bounded expansion, canonical
member paths, nonescaping same-directory symlinks, AArch64 ELF DSOs and GLVND
SONAME. It executes no archived code. It adds the pinned Mesa license texts and
normalizes file/directory permissions independently of checkout ownership/umask.
`mesa-component.json` and `dim-component.json` enter the component manifest and
SHA256SUMS.files; the staged-image checker rechecks their actual installed bytes.
Image hashes must come from a real completed image build; this integration did
not rebuild a rootfs or claim new flashable-image hashes.

Producer metadata is constrained independently of the candidate lock: source
archive, extra commit, patch, version, exact qualification scope and the complete
eight-record license manifest must match reviewed evidence. Installed receipts
include archive size, patch identity and the license-manifest digest. The image
checker and release packager use the same receipt validator. A release requires
a hash-declared `mesa-component.json` equal to `build-components.json`'s Mesa
component and its approved producer/license fields, before creating output.
An older image cannot acquire a Mesa claim merely by copying a newer source lock.

Local archives must be regular files: nonblocking/no-follow open, held-fd fstat,
exact size and change checks precede/guard the bounded read. FIFOs/directories/
symlinks refuse promptly. Recursive installed directories are normalized0755,
including under umask002; this is covered by an explicit regression fixture.

## Explicit graphics session profile

The root-owned graphics-profile file accepts only `stock` or
`mesa-26.3.1-nv12-r1`. Changing it requires restarting the managed compositor/UI
session in an agreed user-watched test; it does not hot-swap libraries in a
running process. A profile mismatch invalidates compositor health.

`lumenos-graphics-profile` checks trusted paths, the pinned component identity,
actual four DSO hashes, data and symlinks. Candidate selection supplies ONLY this
prefix's LD_LIBRARY_PATH, EGL vendor JSON, GBM backend directory and drirc data.
The compositor and UI apply these AFTER stripping inherited Mesa/GL/GBM/EGL/LD
overrides. The existing UI artifact lock remains explicitly unreleased; no sibling
source build or simulated installed app is introduced.

Sanitization strips **all LD_ and ETNA_ variables**, DRI_ selectors (including
DRI_PRIME), and the existing Mesa/EGL/GBM overrides. Profile/health/loginctl
control subprocesses get a minimal PATH/LANG/LC_ALL environment too: stripping
only the eventual renderer environment would still leave helper processes
exposed to inherited loader hooks such as LD_AUDIT.

The compositor's bounded readiness gate still requires its own current-boot child,
GC600 hardware renderer, active seat/VT, LCDIF and etnaviv FDs and live socket.
Candidate readiness additionally requires a fresh Mesa26.3.1 version log plus
all four candidate DSOs in THAT child's maps, with matching file inode/device:
libEGL_mesa, libgbm, libgallium and dri_gbm. Mixed system/candidate internals or
missing mappings refuse readiness. System GLVND dispatch libraries remain normal.
No silent fallback is reported as candidate success. Process provenance is not a
new NV12/video or Qt-client renderer qualification.

## Dim packaging and prototype gates

`services/lumenos-dim/` is the canonical source. The builder copies its two
Python helpers into `/opt/lumenos/dim/`, config into `/etc/lumenos/dim.conf`, and
both units into `/etc/systemd/system/`. Both units have boot links but are SKIPPED
unless their explicit default-absent markers exist:

- `/etc/lumenos/sensors/enable-dim-prototype`
- `/etc/lumenos/sensors/enable-presence-cam-prototype`

Generic-image checks reject those markers. This follows the existing sensor
qualification boundary: packaging does not enable a provisional camera/backlight
feature on an unattended new image. These units do not gate NM/SSH/firstboot.

The provisional camera feeder consumes `/dev/video10` after camhub, never raw
video0. It depends on the already source-pinned patched multi-reader loopback,
but this new GRAY8 conversion path is still hardware-unqualified. GStreamer
tools/base/good packages are mandatory, not a silent available-package intersection.
Existing tmpfiles owns shared `/run/lumenos`; stopping the feeder does not remove
other sensor state. Finite stop and no automatic restart avoid a camera restart
loop. SIGTERM unwinds the GStreamer child with bounded cleanup.

Config strips inline comments and validates finite numeric bounds. Motion retains
its epoch timestamp contract; a separate `/run/lumenos/presence-health` monotonic
heartbeat is refreshed on every complete frame, even while still. Missing,
invalid, future or stale health means FULL brightness. This prevents a dead/hung
feeder's old motion timestamp from leaving the panel dark. A replacement gesture
or PIR source must adopt that liveness contract explicitly. Dim stop restores the
configured backlight through the same helper. This remains a prototype: physical
motion sensitivity, frame freshness/stride/ownership, wake/stop/failure behavior
need user-watched qualification before enabling it by default.

## Static final-root dependency check

After all packages, overlays and Mesa data are installed and temporary mounts are
removed, `build-image.sh` runs `image/audit-mesa-dependencies.py` before mkfs.
Only host `readelf` executes. The checker follows the four private AArch64 DSOs'
`DT_NEEDED` closure within the staged root, checks exact GNU version names against
each named provider, and refuses unsupported RPATH/RUNPATH or missing providers.
It never uses host libraries or executes target ELF, ldd, constructors or GPU APIs.

`mesa-static-dependencies.json` is bound to the approved component receipt and
records image-relative paths and byte hashes. Root-image validation rechecks all
reported object bytes; `build-components.json`, artifact hashes and release
packaging require the same report. An old image cannot acquire a new audit claim
just by sitting beside a newer Mesa lock. Both the Mesa component and static
report are required artifact-list entries; optional dim/UI receipts are included
when present.

PASS means **static dependency/version checks only**. The report explicitly says
dynamic symbol resolution and loader cache/hwcaps are not modeled. It does not
prove unversioned/lazy symbols, IFUNC, plugin behavior or target runtime readiness.
Final-image loader/RTLD_NOW evidence and the relocated-prefix on-glass checks
remain separate gates. The local 16-object tool preview uses pinned Mesa bytes
plus copied libraries from an **older** staged root; it is not a new final-image
qualification or a replacement for generating the report in each actual build.

## Next on-unit checks (Claude runs; user present)

The opt-in `lumenos-media-play --clip FILE` additionally requires the explicit
root-owned `/etc/lumenos/media/enable-player-prototype` marker and matching
healthy candidate session. The marker is absent and forbidden in generic images;
missing/untrusted marker refuses before querying the session or opening a clip.
No autoplay unit, profile switch, Qt embedding or decoder/converter fallback is
provided. Its fixed graph/runtime plugin checks are software preparation only;
the operator enables a test path after the separately agreed qualification steps.

1. Keep the live legacy/CMA128 baseline. Collect the already planned clock/CMA/
   PMU/video measurements without a candidate-kernel prerequisite.
2. Run the [exact edge protocol](display-edge-diagnosis.md), distinguishing source
   cropping from physical clipping and native axes from rotated console axes.
   No porch/bridge change has been made.
3. In an agreed bounded session, select the packaged `/opt` candidate and verify
   four mapped DSOs,26.3.1/GC600, normal RGB desktop, strict NV12 import/playback,
   console rollback and stock-profile restoration. Repeat start/stop. Qualify a
   real pinned Qt client separately when its release exists.
4. Test dim alone first using regular-file liveness input and watched backlight;
   verify missing/stale heartbeat and stop return FULL. Only then separately
   qualify the loopback feeder concurrently with camhub, preserving other sensor
   outputs on stop. Keep the markers absent until that qualification is accepted.

Held lemonshatter restore.rs/lib.rs/sdp/main.rs are unchanged. Real device-write,
privilege and player command registration is still outside this integration;
frontend preview/unavailable states must remain honest until that engine work is
approved. No new backend-auth or hash-pin mutation is authorized by these files.
