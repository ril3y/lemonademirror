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

## V4L2 allocator UAPI additions

videodev2.h, v4l2-common.h, v4l2-controls.h and dma-buf.h come from the same
staged Linux6.18.60. They are processed by its OFFICIAL headers_install.sh
and native-host unifdef, not manually redefined. Raw/source+installed hashes,
script and source identity are in headers-install.json. License/SPDX/syscall
exception notices retained. No kernel implementation links into the runner.
The generated headers are system includes (-isystem) so an unused Linux
inline timeval helper's sign-conversion warning does not disable project
-Werror/-Wconversion. Native and ARM64 static assertions pin every used
new UAPI size/ioctl/fourcc. The header-processing hosttool is not shipped.
