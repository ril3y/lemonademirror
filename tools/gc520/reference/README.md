# Legacy 2D source inspection, not a driver

This host-only helper reads an explicitly selected, hash-pinned `etna_viv`
snapshot as data. It never executes legacy programs, queries a device, imports
buffers, emits an executable GPU stream or changes the M0 capability set.

The required upstream revision is recorded in `source-contract.json` together
with seven independent file hashes. No repo is fetched automatically. The
snapshot is an analysis input, not a runtime dependency or image payload.

```sh
python3 source_audit.py --source /path/to/pinned/etna_viv > reference-state.json
python3 -m unittest -v test_source_audit.py
```

The deliberately restricted recognizer extracts ten constant state writes
from the legacy straight-alpha example. It accepts only integer constants,
known macro fields, shifts and bitwise operations; no Python `eval`, C program
execution or general-purpose C parsing is involved. Missing/duplicate states,
unknown expressions and modified source snapshots fail rather than becoming
new hardware capabilities.

For an independent compiler check of the decoded addresses/values:

```sh
python3 source_audit.py --source /path/to/pinned/etna_viv --emit-c-check > constants.c
cc -std=c11 -fsyntax-only -I /path/to/pinned/etna_viv/src/etnaviv constants.c
aarch64-linux-gnu-gcc -std=c11 -fsyntax-only -I /path/to/pinned/etna_viv/src/etnaviv constants.c
```

Both commands compile constant assertions only. No executable is produced or
run. Check that the inspector succeeded and produced all20 assertions before
invoking a compiler; an empty redirected file is not a successful audit.

The resulting `ALPHA_MODES=0x32110000` and `COLOR_MULTIPLY_MODES=0x11` describe
the legacy reference, **not** a validated premultiplied Qt surface, global
opacity, GC520 revision or production composition recipe. See
`docs/lumenos-gc520-reference-contract.md` for the source-level constraints and
the performance consequence of the planar example's intermediate surface.
