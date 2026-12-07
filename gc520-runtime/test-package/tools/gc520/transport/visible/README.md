# One-frame native RGB presentation proposal

Offline/source-validated proposal; never executed by its author. This is a
visible operation requiring separate user authorization, watched/tone-first.
The qualified GC600 kiosk stays the default. This is one immutable frame,
not a streaming renderer, overlay test, generic accelerator or panel60 claim.

The existing paused G1 fixture is decoded; GC520 performs the already-proven
BT.601-limited CSC plus CCW conversion into a private mxsfb native dumb target.
One source import and one target import, one 1774-word/120-band submit. Before
mapping a visible surface, require exact bytes/guards/source integrity and a
known successful fence. `render.c` differs from the qualified native renderer
only at the success-return lifetime boundary: retain the render context,
imports, owner export/map and producer sample until consumer retirement.

The actual adapter `client.c` connects once to the existing parent socket,
checks SO_PEERCRED PID8462/UID1000, binds the required globals, and gates the
single LVDS-1 output/1920x1080@60/scale1/transform90/one advertised seat. It does
not bind input. Registry/role configuration completes before GPU work. Require
explicit XR24+LINEAR modifier advertisement (INVALID is insufficient), fullscreen
configuration, the exact live GC520 profile and known render result. Import one
1920x1080 XR24 buffer at offset64/stride7680 and declare buffer_transform90,
so its logical surface is 1080x1920. This matches the existing output transform.
It creates no FB or plane state, requests no DRM master, stops no service.

Require actual wp_presentation feedback: VSYNC/HW_CLOCK/HW_COMPLETION,
CLOCK_MONOTONIC, one matching output and refresh16..17ms. ZERO_COPY is reported,
not fabricated or required for the single-frame visible milestone. In pinned
Weston it means assignment to a non-cursor hardware plane. Without it, the
presentation was copied/composited and there is no direct-scanout claim.
The client holds the frame for eight seconds, pumps ping/events, then detaches
its buffer, acknowledges detach sync, removes its own xdg roles/wl_surface,
acknowledges role-removal sync and waits for actual wl_buffer.release while
keeping the wl_buffer object alive. Presentation feedback alone never retires storage.
Only then may qualified cleanup drop GPU imports/owner/producer resources.
After release it destroys the wl_buffer object and requires a final server sync. Parent
health and the observer still determine whether the original UI actually returned.

Source trace: Weston14.0.2 kiosk-shell maps and activates a new root tree;
activate records focused_surface even with keyboard-only input. Its removal
selects and reactivates the old same-output tree. One advertised seat is a
required source-path precondition, not runtime proof of restoration. If the
parent fails, or release/detach cannot be confirmed, stop and report uncertainty;
never reset/restart the parent or automatically switch to a DRM takeover.

Default `make check FIXTURE=/absolute/path/expected-nv12.bin` executes only the
native guarded fake, never the adapter, any ARM ELF, codec, socket or GPU.
`adapter_host.c` includes the actual adapter with its device main discarded and
fake IPC callbacks: it tests fatal-before-ready ordering, finite-pump branches,
output-removal handling and JSON serialization. Its linked undefined-symbol
allowlist/ISA/name guard is checked by the recorded offline compile script.
The fake adapter is not a fake compositor or runtime presentation qualification.
Device and static launcher targets are compile-only, even when native ISA.
Generated protocol C/headers and all binaries are excluded from source patches.

The launcher is STATIC so it replaces the full inherited environment before
executing dynamic timeout/client code. The fixed environment contains only
PATH, LANG, LC_ALL, XDG_RUNTIME_DIR and WAYLAND_DISPLAY. No LD_*, ETNA_*, DRI_* or
GST_* inheritance reaches that loader. It takes no arguments and refuses UID
other than1000. The /run-only units have no Install section or boot enablement,
no PAM/TTY/seat takeover, no automatic restart and stop only this demo service.
A separately armed35s timer survives SSH loss. The client watchdog is30s TERM
with8s cleanup allowance; service RuntimeMaxSec38/TimeoutStop8 add bounds.
None of these prove that a blocked kernel operation can be killed.

Use the handoff manifest for review, hash checking, staging, baseline/alert,
independent timer arming, one authorized run and observer verification. No unit
or executable may be started simply because a source patch applied cleanly.
`verify_visible.py capture.json --exit 0` validates SAVED software evidence only;
its PASS explicitly still requires original Weston+Cog/service/socket health,
no new graphics/decoder faults and confirmation of visible content and UI return.

Read RETIREMENT-R2.md for the failed r1 evidence, exact source lifetime trace
and corrected role-before-release ordering. No r1 appearance/restore was observed.
