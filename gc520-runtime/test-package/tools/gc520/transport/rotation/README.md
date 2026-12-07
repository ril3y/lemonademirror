# Rotation queue: host geometry and oracle

This additive component prepares the next rung while the A2b foreign-allocation
rung is reviewed. It has no device target, ioctl, BO import, packet sequence,
rotation CLI registration or production fallback. GC600 GL remains the default.
No device execution, query or staging occurred during development.

Run `make check` here to compile and execute only the native CPU checker after
its filename/ELF-machine/import guard. `make CC=aarch64-linux-gnu-gcc
BUILD=build-arm64 all` is compile/link only; never run its result via binfmt.
The guard rejects that cross-built ELF on this x86 host before executing it.
ASan/UBSan is supported; leak checking was disabled in the reported run.

The code reuses M0 descriptor types without modifying M0 validation or its
rotation decline. `lr_plan_frame` validates one immutable AR24 LINEAR rotation
operation, opacity255/no-blend, source/target different storage identities,
bounded nonoverlapping CPU storage. It does not qualify a GPU operation.
`lr_encode_disabled` always returns UNSUPPORTED on a valid rotation frame and
zeros the entire record, including counts/words/relocations. The CPU oracle is
for test expectations only, not a renderer or fallback.

See DESIGN.md for exact coordinates, source grounding and lowering gates.
