# GC520 upstream plan (proposal, needs owner approval)

Status 2026-12-07: **nothing has been submitted or published.** This plan orders
the work, names the gates, and says what each target project expects. Every step
that sends code, messages or releases outside this machine needs a separate
explicit OK from the owner.

What we have to offer, all proven on silicon (see
[the bring-up log](lumenos-gc520-bringup-log.md)):
- A working GC520 (model `0x520`, revision `0x5341`) 2D command-stream path on
  the **stock etnaviv kernel UAPI**. It covers COPY, alpha OVER, owned rotation,
  BT.601 NV12 to RGB CSC, and fused CSC+rot90. It imports dmabufs from the
  Hantro G1 decoder and the mxsfb display.
- A 60 fps zero-copy video path: decoder, then GC520, then direct scanout.
  299/299 consecutive vblanks.
- An independent CPU oracle with vectors. The OVER arithmetic model is
  measured and matched bit-exact. Evidence lives in `tools/gc520/upstream/`.

No kernel patch was needed, so there is **no kernel pull request** unless a
real defect turns up.

## Gate 0: provenance and licence audit (must pass before anything goes out)

1. **Provenance review.** The project did a local static analysis of the
   vendor `libGAL` (sha `75bba34b…`, see `tools/gc520/upstream/rnndb-notes.md`).
   The evidence package explicitly does *not* claim an audited clean-room
   process. Before publishing code:
   - List every register, value and packet layout the transport uses, and
     record its source for each one. Acceptable sources:
     - public etna_viv rnndb (MIT, pinned `ee40262d`)
     - public Mesa or libdrm
     - our own silicon measurement
     - the vendor static analysis, which must be flagged
   - Anything whose only source is the vendor analysis gets removed,
     re-derived from public docs or measurement, or held back. Today the only
     known item is the unknown `COLOR_MULTIPLY_MODES` bit 21, which we
     deliberately do **not** set.
   - No vendor code, disassembly or headers go in any repo. This is already
     policy; re-verify it with a grep and history audit.
2. **Licence.** The transport is `SPDX: MIT` today. MIT is compatible with all
   targets: Mesa (MIT), GStreamer (LGPL-2.1+ allows MIT-licensed files),
   libdrm (MIT), and the kernel (GPL-2.0, MIT/dual is fine).
   - Confirm every file has an SPDX header.
   - Confirm CREDITS/NOTICE are right.
   - Choose an author identity for public commits (a name or handle). Never
     use the private email unless the owner says so.
3. **Strip project-specific bits.** Remove hard-coded Mirror paths, Weston
   PIDs, the 1080×1920 tuple, and agent-mail/run tooling from anything public.

## Step 1: standalone open-source library (recommended first, lowest risk)

- **What:** a new public repo, e.g. `gc520-2d` / `libetna2d`. It contains:
  - a small C library: device open, BO and dmabuf import, command-stream
    builder for the proven ops, submit and fence
  - a CLI demo
  - the CPU oracle and vectors as the test suite
  - a README with the exact qualified core identity and an explicit
    "other revisions unverified" warning
- **Why first:** no external maintainer gate, so we control quality and pace,
  and it gives later upstream proposals something concrete to point at.
- **Effort:** moderate. Mostly refactoring `tools/gc520/transport` into a
  library API plus docs; codex is already building the product library
  (image item 2), which is the same refactor.
- **Owner decisions:** repo name and owner account, licence (MIT recommended),
  public author identity.

## Step 2: register documentation (etna_viv rnndb and Mesa `src/etnaviv/hw`)

- **What:** small documentation-only changes to the 2D state XML:
  - confirmed semantics we measured: the alpha/blend modes used, CSC
    coefficient behaviour, rotation fields
  - a note recording the bit-21 observation as **unknown**, asking for
    corroboration. No functional name, no generated-header change.
- **Where:** Mesa's etnaviv `hw/` XML (via a Mesa GitLab merge request,
  `etnaviv:` prefix, Signed-off-by per Mesa policy). Possibly also etna_viv,
  which is effectively archived; Mesa is the live copy.
- **Expect:** maintainers want register facts backed by traces or
  measurements and no speculative names. Our evidence package was written to
  that standard. This step is small and reviewable.
- **Gate:** Gate 0 provenance done; each documented fact cites our silicon
  evidence, not the vendor analysis.

## Step 3: GStreamer element (highest user value, most review effort)

- **What:** a `gc520convert`-style element (or a generic `etnaviv2d` element
  scoped to qualified cores):
  - dmabuf in and out, NV12 to RGB CSC plus 90/180/270 rotation in one pass
  - zero-copy with v4l2codecs decoders and kmssink/waylandsink
  - Upstream has no etnaviv 2D element today. NXP's downstream
    `imxvideoconvert` relies on the proprietary G2D library, so this fills a
    real gap for i.MX8M Mini users.
- **Where:** gst-plugins-bad via GitLab merge request, following GStreamer
  coding style and LGPL headers (our MIT files can be included).
  - Expect review of caps negotiation, allocation queries, dmabuf
    import/export, buffer pool behaviour and tests.
  - Expect a long review cycle.
- **Prereq:** step 1 library stable; ideally a second GC520 or GC320 board
  owner to test, or a clear `qualified core` capability gate.

## Step 4: optional / later
- **Mesa Gallium 2D or a compositor offload path:** no existing interface fits.
  Discuss on the Mesa etnaviv issue tracker or IRC before writing code. Not
  recommended until steps 1–3 land.
- **Weston plugin or renderer offload:** possible later. It's out of scope for
  upstream now, and our product uses direct scanout instead.
- **Kernel:** only if we hit a genuine etnaviv/mxsfb defect, for example an
  hwdb entry. Nothing qualifies today: the live driver reports `customer_id 0`
  and works as is.

## Order and approvals

| # | Step | Public action needing owner OK | Depends on |
|---|---|---|---|
| 0 | Provenance + licence audit | none (local) | — |
| 1 | Standalone library repo | create public repo, first push | 0 |
| 2 | rnndb/Mesa doc MR | open MR on gitlab.freedesktop.org | 0 (1 helps) |
| 3 | GStreamer element MR | open MR | 1 |
| 4 | Mesa/Weston discussions | post to issue tracker / IRC | 1–3 |

Proposed immediate next action (local only): run Gate 0. That means producing
a provenance table for every register and value in `tools/gc520/transport` and
`tools/gc520/m0`, plus a licence/SPDX sweep. Report the result before anything
public.
