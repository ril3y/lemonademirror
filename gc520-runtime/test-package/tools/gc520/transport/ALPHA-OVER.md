# Premultiplied AR24 OVER rung: offline qualification protocol

OVER is already in the reviewed149377ce client. This increment adds host-only
qualification evidence, fixed pixel anchors and this protocol. Production
sources, packets, customer0/exact13-word gate, relocation/cache/fence/quarantine
and cleanup behavior are unchanged. The proposed artifact remains the exact
reviewed CLEAR/COPY-tested149377ce ELF; nothing is staged or executed by Codex.

Scope is **premultiplied LINEAR AR24 source OVER premultiplied AR24 target,
global opacity255 only**, one clipped8×6 RAM fixture. No mask, XR24 variant,
rotation, conversion, scaling, imported buffers, KMS, display renderer or60fps.

## Source and oracle

The already pinned Armada XRender PictOpOver path selects ONE/INVERSED. M0 emits
ALPHA_CONTROL1, ALPHA_MODES0x31000000, zero global colors and PE2.0 color-multiply
modes disabled. This is the already-premultiplied path; do not substitute the
legacy straight-alpha mode0x32110000 or enable a second premultiplication.
Source IDs/header assertions are in the existing M0 provenance, not new vendor
HAL ingestion. This host/source mapping still needs silicon pixel validation.

The byte-domain reference is, for B/G/R/A independently:

`out[k] = src[k] + round(dst[k] * (255 - src[A]) / 255)`

All source/target channels are already premultiplied. Integer nearest-/255 is
the fixed oracle; silicon rounding differences must stop for analysis rather
than trigger automatic tolerance changes. This is not a linear-light/HDR or
arbitrary color-management qualification.

`alpha-pixel-oracle.json` lists all12 written pixels with source, original
background and expected ARGB words. Source alpha covers0/1/127/128/254/255:
zero preserves background,255 copies source, intermediate results differ from
both. Added C anchors pin those cases, the exact blend state, BO access flags,
full target/source CRCs and rejection of non255 opacity/XR24. Existing full
OVER callback-fault and9 post-submit-uncertainty tests remain in the suite.
No device syscalls run in these tests.

## Proposed one-shot watched command after independent review

```sh
/usr/bin/timeout --signal=TERM --kill-after=2s 12s /home/mirror/gc520-a1-live0/le2d-ram-device --device /dev/dri/renderD128 --case over --timeout-ms 500
```

Clean env `{PATH=/usr/bin:/bin,LANG=C,LC_ALL=C}`; existing mirror render access.
Claude manages the authorized watched/tone-first session, staged hash check,
current kernel/node/loader context and exact effective-profile preflight. No
root elevation, KMS master/seat change, second compositor or raw camera.

Exactly two owned4096-byte BOs. Images8×6,32-byte stride,64-byte plane offsets;
source rect(1,1,4,4),destination(2,1,4,4),clip(3,1,3,4). Only destination
x3..5,y1..4 is blended from source x2..4,y1..4. Every other destination byte and
all source bytes, including guards/padding, remain unchanged.

Expected source SHA256:
`e336a9b450a4190d626a3736a586dc12580797d727a8bdac26b515e3ebc5a38d`

Initial target SHA256:
`be4261a1d2267b7413aaf22e0e0128b46ced89cb7bf3de987642b66ba5f49f1f`

Expected OVER target SHA256:
`24530599d5b0b9dbf8865b17af1f2a9dfd1d3b28d48b9ee2b48a7f72af88f013`

PASS needs exit0; case3,state7,error0,cleanup_error0,pixel_match=true,
bytes_compared8192,target_crc32=895132253,source_crc32=2044969099; exact captured
identity and13 feature words; no new GPU/MMU/reset faults; healthy observed
panel. Internally every byte is compared; CRC is diagnostic. `gpu_qualified`
and `scanout` remain false because this is not general/rendering qualification.

ONE submission. Any error, mismatch, timeout, guard/pixel difference, new fault
or observer issue -> STOP, no retry, reset, next rung or rounding relaxation.
Exit3/state9 is indeterminate/quarantined;124/137/signals never pass. The500ms
fence wait and12s watchdog cannot guarantee termination of a blocked ioctl or
cancellation of queued work. Keep stdout/stderr/exit + before/after logs and
panel confirmation. RAM-only jobs can fault shared graphics. No additional
execution authority is granted by this protocol; GC600 GL stays default.
