# GC520 A1: owned-BO RAM transport review candidate

Implementation: [tools/gc520/transport](../tools/gc520/transport/README.md).
Status: **offline implementation and fake-device tests only; device runner
compiled, never executed; no GPU or60fps qualification**.

The new isolated adapter translates the reviewed M0 fixed clear/copy/AR24-over
fixtures into etnaviv UAPI BO tables/relocations. It selects the core by actual
GET_PARAM identity rather than node order; owns two small GEM BOs; balances
CPU cache synchronization; checks output-fence status and every output/source
byte; and retains resources on uncertain completion. The real Linux backend
uses only a render fd and no KMS/camera/disk/PRIME/reset operations.

Linux6.18.60's submit path can queue a job before failing sync_file_create.
Therefore an ioctl error is not proof of no job: the client quarantines, refuses
reuse/cleanup and exits without retrying. Kernel-held job references must outlive
process teardown. A watchdog is not a cancellation guarantee and even RAM-only
execution can fault shared graphics. These remain device-review concerns.

Host fault injection, independent packet-to-RAM decoding, independent Python
fixture construction, C/ARM ABI assertions and compile-only device builds
provide review evidence. They do not establish real allocation/cache/fence
behavior, live effective features or pixel correctness on GC520rev5341. Target
6.18.60-dirty version agreement does not prove source equality. The metadata
profile and later watched-session checks remain explicit gates.

A1 does not implement imported decoder buffers, rotation/NV12/scaling/global
opacity, scene rendering, asynchronous lifetimes or scanout. A2 adds imports;
operation qualification precedes compositor/KMS integration and full-portrait
frame-time measurement. The GC600 GL default, held lemonshatter core and all
image/service profiles are unchanged. No hardware action is authorized by this
document or successful host tests.

The first watched metadata preflight (no submit) reported customer0, whereas
the initial binary pinned a conditional customer0x204 database candidate. It
was correctly held before any allocation/submission. The observed-profile
correction requires the captured identity AND exact13 effective feature words;
it changes no commands/fixtures or operation scope. See
`tools/gc520/transport/observed-profile.json`. The earlier ELF hash is obsolete
for this device; review the rebuilt artifact before any separately authorized run.
