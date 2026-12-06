# UAPI provenance

The four `uapi/` files are byte-identical snapshots from the already staged
Linux6.18.60 source at the paths/hashes in `../source-identities.json`.
No kernel implementation is copied, built or linked. The new transport and
host tests are MIT-licensed; individual copied UAPI license notices are retained.

- `drm.h` and `drm_mode.h`: their embedded permissive notices remain intact.
- `etnaviv_drm.h`: GPL-2.0 WITH Linux-syscall-note.
- `sync_file.h`: GPL-1.0+ WITH Linux-syscall-note (GPL2 copy supplied for the
  later-version option).

The original GPL2 text and Linux-syscall-note exception are in `licenses/`.
`le2d_transport.h` scopes a blank `__user` definition around these raw headers;
no ABI fields or constants are synthesized/rewritten. It is not defined while
compiling kernel code (no kernel code is compiled). Native and AArch64 compile
assertions check the used ABI layouts and submit ioctl number.
