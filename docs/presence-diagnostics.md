# Diagnose the native presence source before tuning it

The user-watched synthetic dim matrix passed all six cases on the live unit
(2026-12-06): full/predim/off, motion wake, stale heartbeat -> FULL, valid quiet
hours -> OFF, quiet exit and stop/restore -> FULL. Source detection is **not
qualified**: the provisional GRAY8 whole-frame mean score did not respond to a
deliberate wave. Production source/dim activation and boot persistence remain off.

Do not lower a threshold into the observed noise floor. First establish valid
frame layout, optical response and byte interpretation. The old `fdsink` reader
assumes width*height tightly packed frames; the operator's later byte-count test
supports that assumption for the observed 48x36/96x72 runs. It is no longer a lead
finding, but the helper still verifies actual layout. A stable mean near 128 alone proves nothing about
whether the data are luma, chroma, correctly framed or showing the intended view.

## Scalar-only bounded diagnostic

`scripts/camera/diagnose-presence.py` prints a plan by default; no GI or camera is
opened. `--capture` explicitly performs the separately agreed user-watched camera
operation on **shared /dev/video10 only**. camhub remains the sole raw video0 owner.
It does not publish motion/health, change backlight, run a model, show/save images
or modify any service. Only a 32x24 sampled grid is retained between samples in
RAM; output contains aggregates and a short sample hash, not grid/pixel values.

The capture implementation uses bounded appsink pull, a one-buffer dropping queue,
actual GstVideoMeta stride/offset when present (VideoInfo otherwise), extent checks
and buffer-map lifetime. It supports only current single-plane/single-memory
UYVY/GRAY8 system buffers; unsupported layouts fail instead of guessing.
See the primary [appsink API](https://gstreamer.freedesktop.org/documentation/app/appsink.html),
[video layout metadata](https://gstreamer.freedesktop.org/documentation/video/gstvideometa.html)
and [VideoInfo layout](https://gstreamer.freedesktop.org/documentation/video/video-info.html).

The native comparator explicitly requests MMAP/SystemMemory and caps matching the
relayed live query: UYVY 1920x1080@30. Re-query before later tests and use input flags
if the accepted producer profile differs. GRAY8 mode preserves original auto-I/O
conversion; source caps and I/O mode are logged. A second GRAY8 run with
`--io-mode mmap` isolates auto/DMABuf-vs-MMAP behavior. This is an explicit
comparison, not a silent capture fallback or a claim those paths are equal.
Capture needs Python GI namespaces Gst/GstVideo; they are not available on the
host used for pure tests, so this GI path is **prepared, not target-tested**.

On the booted Debian unit, the diagnostic-only dependencies are `python3-gi`,
`gir1.2-gstreamer-1.0` and `gir1.2-gst-plugins-base-1.0` from its configured distro
repositories. Installing them does not run this capture tool or activate a source.
Preflight without a pipeline/device operation:

```sh
sudo apt-get install --no-install-recommends python3-gi gir1.2-gstreamer-1.0 gir1.2-gst-plugins-base-1.0
python3 -I -c 'import gi; gi.require_version("Gst","1.0"); gi.require_version("GstVideo","1.0"); from gi.repository import Gst,GstVideo; print(Gst.version_string())'
```

These are not a reason to fall back to an unframed byte reader, switch devices,
change the browser sandbox or enable the provisional source. Capture still needs
the separately agreed user-present session.

In the user-present/tone-first session, no other characterization reader active:

```sh
python3 -I scripts/camera/diagnose-presence.py --mode native
# Actual camera operations, run one at a time with the agreed physical stimulus:
timeout --signal=TERM --kill-after=2s 20s python3 -I scripts/camera/diagnose-presence.py \
  --capture --mode native --stimulus cover --seconds 12
timeout --signal=TERM --kill-after=2s 20s python3 -I scripts/camera/diagnose-presence.py \
  --capture --mode gray --stimulus cover --seconds 12 --width 96 --height 72
```

Clear view for the first 4 seconds,
completely cover **the camera lens** for the next 4, then uncover for the last 4. Announce
the timing to the person before running; the helper does not emit audio. Keep the
on-glass UI and root dimmer independent/inactive for this diagnosis. Inspect
elapsed/phase, layout/stride/offset/buffer bytes, advancing PTS and the scalar
response. Exit0 means collection completed, not detector qualification.

## Interpret the observations

- Native mode reports declared UYVY luma (odd bytes) and an explicitly labeled
  alternate byte parity. The alternate is **not** silently used as luma. Linux's
  [packed YUV format table](https://kernel.org/doc/html/v6.5/userspace-api/media/v4l/pixfmt-packed-yuv.html)
  defines the distinction. If only alternate parity responds to occlusion, prove
  and correct the source format contract before any production reinterpretation.
- If neither native parity responds to full occlusion, check the intended physical
  camera/FOV, source delivery/caching and producer path; threshold changes cannot
  create a missing optical response. Advancing sequence numbers alone do not prove
  changing pixels. Stream-copy of UYVY by camhub is not compression.
- If native luma responds but converted GRAY8 does not, inspect conversion/framing
  and queue/PTS delay. This diagnostic retains sample boundaries; compare against
  the old fixed-size byte-stream reader and the operator's original script.
- If both respond to cover/uncover, repeat with labeled still/wave/still using
  `--stimulus wave`. Compare mean absolute change, signed median, fraction of
  changed cells, median-subtracted changed fraction and maximum local3x3 residual.
  Uniform exposure shifts and isolated hot pixels must be separated from local
  coherent motion. The existing native median-subtracted score is a comparator,
  not a guarantee this path is correct or already calibrated.

Only after correct capture and labeled signal separation should a new detector
score/threshold be chosen and verified under real still/wave/exposure changes.
No new production threshold or root backlight activation is provided here.

## Host verification

`python3 -I -m unittest discover -s tests -p test_presence_diagnostic.py` exercises
padding/offset/parity/extent rejection and scalar-score counterexamples, no GI or
device. Seven tests pass. They prove those pure transformations, not camera behavior
or an accuracy/sensitivity claim. Held Rust/SDP files are unchanged.
