# LumenOS Mesa candidate — build recipe (source of truth)

This directory is **how to build** the qualified Mesa for the Mirror's Vivante
GC600 (etnaviv), with the NV12 YUV-tiler fix that makes zero-copy video import
work. The compiled result is a *cache* of running this recipe — the recipe here
is authoritative.

## The artifact it produces

- **File:** `mesa-26.3.1-nv12-r1.arm64.tar.xz`
- **sha256:** `71de3e04dac44500128e1d004bad4f394394c05b18548c71cd9fe9ca5d0ae8ee`
- **Contents:** `libEGL_mesa`, `libgbm`, `libgallium-26.3.1.so` (etnaviv inside the
  megadriver), the GBM backend, and a candidate `50_mesa.json` — a *private
  prefix*, not a system Mesa replacement.
- **Status:** on-glass display-runtime gate PASS (real Mesa 26.3.1 / GC600, NV12
  two-plane import, 30 fps / 0 drops). See `docs/lumenos-gpu-optimization.md`.

## Build steps (authoritative scripts)

Run inside the pinned build environment (`Containerfile.buildenv`), offline:

1. `fetch-inputs.sh` — fetch + pin the exact Mesa 26.3.1 source and deps
   (verified against `INPUTS.sha256`).
2. `build-offline.sh` — cross-build Mesa 26.3.1 for arm64 with the options in
   `build-options.json` and the NV12/YUV-tiler fix (see `build-recipe-r2..r6`).
3. `finish-candidate.sh` — offline layout audit + package into the `.tar.xz`.
4. `verify-layout.py` / `target-abi-probe.py` — qualify the megadriver layout and
   target ABI (glibc/libstdc++) before staging.
5. `run-candidate.sh` — the isolation wrapper that selects this prefix for a
   single process WITHOUT touching system Mesa/GLVND (how it's loaded at runtime).

The `build-recipe-r*.txt` files are the change log from r2→r6 (why each revision);
`identity.json` records the final build identity.

## Where the built binary lives (cache, not in git)

The 21 MB binary is NOT committed to git (blobs bloat history). It is kept as a
checksummed cache in these durable locations — always verify the sha256 above:

- **zeus (ZFS):** `/fast-pool/home-ril3y/lumenos-artifacts/`
- **QNAP:** `/mnt/cache/appdata/lumenos-artifacts/`
- Build tree (may be cleaned): `/fast-pool/build/arm64-trixie/work/build-r5/`

The image build fetches it from one of these by path/LAN and pins the sha256. If we
ever want it literally in-repo, add it via **git-LFS** rather than raw git.

> Do not replace system Debian Mesa/GLVND with this. It is selected only for the
> managed compositor/UI/media session, after environment sanitization.
