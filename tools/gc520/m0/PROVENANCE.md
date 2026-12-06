# Source and implementation provenance

This component's descriptor, validator, recorder, CPU reference, mock decoder
and host CLI are newly written MIT-licensed code. The repository's MIT license
applies; there is no linked/vendor binary or copied HAL implementation.

Functional packet/register constants were checked against these primary inputs:

- Etnaviv/libdrm sample at commit
  `18dbf64e61e8952c602f2067c08a2121d6c38c80`,
  [`tests/etnaviv/etnaviv_2d_test.c`](https://android.googlesource.com/platform/external/libdrm/+/18dbf64e61e8952c602f2067c08a2121d6c38c80/tests/etnaviv/etnaviv_2d_test.c)
  (Git blob `e774ce9c5dd2ccaeb8815e1595659994b1977403`).
  This is a clear-to-RAM example, not proof of copy or this GC520 revision.
  In particular the prototype does not retain that sample's READ-only destination
  relocation: target records are explicitly READ|WRITE.
- Register header snapshot
  [`state_2d.xml.h`](https://android.googlesource.com/platform/external/libdrm/+/d8ed3020112ded2e210e652f5a8f367d5f847157/tests/etnaviv/state_2d.xml.h)
  at commit `d8ed3020112ded2e210e652f5a8f367d5f847157`, Git blob
  `715eed445358a61e6ee333c85a2a20bac56ba7f1`, supplies the independently pinned
  source/destination addresses, PE2.0 format-field placement and command values.
- Etnaviv's [2D register semantics](https://github.com/etnaviv/etna_viv/blob/master/rnndb/state_2d.xml)
  explain source absolute coordinates, format fields, alpha/rotation and filter
  state. That branch URL is research context, not an independently frozen
  trace/approval for the unimplemented packet families. No generated header is
  vendored from that mutable URL.
- Actual staged Mesa26.3.1 `src/etnaviv/hw/cmdstream.xml.h` and
  `state.xml.h` establish LOAD_STATE, DRAW_2D and PE2D-flush encodings. Input hashes
  are in `source-inputs.json`. Mesa's generated-header attribution names
  Wladimir J. van der Laan, Christian Gmeiner, Lucas Stach and Russell King;
  the Etnaviv register definitions use the MIT license.
- xf86-video-armada commit `f6e3128e762f6541d3168fff166dc13c01ddbe58`,
  `etnaviv/etnaviv_render.c` (PictOpOver table and consumer paths),
  `etnaviv/etnaviv_op.c` (PE2.0 blend emission) and `etnaviv/etnaviv_op.h`
  (blend descriptor). The exact etna_viv submodule/header and source hashes are
  recorded in `armada-alpha-source.json`. These establish the new narrow
  premultiplied blend state, not target execution or geometry qualification.
  Source names Russell King and its per-file/COPYING license terms; only numeric
  register semantics are used here, with newly written encoding and tests.
- Inspected Linux6.18.60 `etnaviv_gem_submit.c`, `etnaviv_cmd_parser.c` and
  `etnaviv_buffer.c` establish the future UAPI/validation/cache/fence context.
  This component does not copy those GPL implementations or call that UAPI.

The CPU color reference is an explicit Q8 approximation, not a GPU register
decoder: limited601 uses R298C+409E/G298C-100D-208E/B298C+516D;
limited709 uses R298C+459E/G298C-55D-136E/B298C+541D, with C=Y-16,
D=U-128,E=V-128, +128 rounding and /256 saturation. Alpha uses premultiplied
source-over and integer rounding by255. These definitions make expected test
pixels reviewable and do not assert exact GC520 filtering/rounding.

Packet correctness currently means agreement with an independently written RAM
mock for the restricted clear/copy and premultiplied AR24-over subsets. No command trace, rea session,
firmware dump, GPU run, pixel readback or performance measurement was produced.
The raw recorder is not an ioctl-ready stream: address words remain zero and
require a future reviewed relocation/import/lifetime adapter.
