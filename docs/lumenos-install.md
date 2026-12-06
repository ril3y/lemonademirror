# LumenOS partition-level Install (reference-unit analysis)

How LumenOS is written onto a Mirror's eMMC **without** a whole-device restore. This is the
reviewed software/analysis recipe — **not** an approval to perform writes.

> ⚠️ **Flashing can brick your Mirror. Do not interrupt power/USB during an install.** Recovery is
> via SDP + your verified backup; read `lemonshatter/docs/reversibility.md` (FLASHING SAFETY) first.
> The write path arms only on explicit confirmation after that warning, once the remaining
> host-code items close. With no sacrificial board for a full hardware proof, we accept the standard
> residual brick risk — same posture as any vendor firmware flasher.

Authoritative source + machine-readable policy:
`agent-mail/lumenos-install-recipe-20261204/{recipe.txt,partition-policy.json,gpt-verification.json}`
(offline policy checks pass; derived for the captured 15,678,308,352-byte unit — no universal-layout
claim follows from matching a board model).

> Scope: the current single-root **ext4** bootstrap inherited from lemonademirror, booting under the
> **stock, untouched** signed SPL/U-Boot. It does **not** implement the proposed RAUC A/B /
> immutable-initramfs design — that needs its own image/profile (today's firstboot grows one ext4
> across all of `userdata`).

## Write / preserve set

Install writes **#9 plus personalized #4**. A pristine provisioning may additionally require the separately reviewed final env transaction; an already provisioned unit preserves its verified working env byte-for-byte. Everything else stays preserved. LBAs are
512 B, GPT numbering is the authority (`#4` = `mmc 2:4`; a Linux node name is not the target).

| # | Name | First→Last LBA | Policy |
|---|------|----------------|--------|
| 1 | dtbo_a | 16384→24575 | **preserve** |
| 2 | dtbo_b | 24576→32767 | **preserve** |
| 3 | boot_a | 32768→163839 | **preserve** — host-side per-unit provisioning derives the **TAS5806/5805 amp DSP tables** from it; firstboot does not install amp tables |
| 4 | boot_b | 163840→294911 | **WRITE** — personalized FAT16 image |
| 5 | misc | 294912→303103 | **preserve** — Android BCB/slot metadata; do not touch |
| 6 | metadata | 303104→307199 | **preserve** |
| 7 | presistdata | 307200→309247 | **preserve** (spelling literal) |
| 8 | super | 311296→14991359 | **preserve** — firstboot reads `vendor_a` (Wi-Fi/BT fw+NVRAM+CLM) from the whole LP super |
| 9 | userdata | 14991360→27246591 | **WRITE** — raw ext4 root image **prefix** |
| 10 | fbmisc | 27246592→27248639 | **preserve** |
| 11 | vbmeta_a | 27250688→27252735 | **preserve** (AVB; no rewrite/unlock) |
| 12 | vbmeta_b | 27254784→27256831 | **preserve** |

Independently confirmed from the offline backup's first/last 1 MiB slices: both 128-entry GPT
arrays are byte-identical and CRC-valid, exactly #1–#12 used, **no #13** (entries 13–128 all-zero).
Also preserve the protective MBR, **both** GPT structures, every GUID/type/attr/name, all
inter-partition gaps, and the tail.

### GPT anomaly — record, do not "repair"
The **primary** header (LBA1) advertises a stale ~13 GiB extent (`AlternateLBA 27262975`,
`LastUsableLBA 27262942`); the physical-end **backup** header describes the real 14952 MiB device.
Both arrays share CRC `0x26c80041`. Install must **use actual HW0 capacity, not the primary's stale
`AlternateLBA`**, and must **never** silently repair/relocate/expand the GPT. Any unexpected
extra/duplicate/overlapping entry must **refuse** the profile, not be ignored.

### Never write (outside HW0)
`boot0`, `boot1` (incl. the final-sector `!KS` wrapped RPMB key), RPMB, GP1–4, MMC config, OTP/fuses.
The installer must not expose generic repair/programming for them.

## Payloads

- **`userdata` #9** — write a raw **ext4** image at partition-relative 0, label `MIRRORROOT`.
  Partition capacity 6,274,678,784 B (5984 MiB). Our staged `lumenos-rootfs.img` is 3,670,016,000 B
  (`ROOT_MIB=3500`, = 3.418 GiB — enforce the **actual stat/decompressed length**, not a rounded
  "3.5 GiB" or the compressed size). Write exactly that prefix — no sparse-skip, no trim, no
  auto-zero of the remainder, no streaming past the declared end. firstboot later `resize2fs`-grows
  the *filesystem* within #9 (it does not grow the GPT partition).
- **`boot_b` #4** — write one complete **personalized** FAT16 image (`mkfs.vfat -F16`), label
  `MIRRORBOOT`, 64 MiB exact (zero raw-image headroom; reject anything even one sector larger).
  Files: `/Image`, `/imx8mm-mirror.dtb`, a **valid legacy** `/boot.scr`, and `/mirror-config.txt`.

### Personalization is required
`build-image.sh` emits `@@MIRROR_BOOTSCR_SLOT@@` / `@@MIRROR_CONFIG_SLOT@@` **placeholders** — the
staged `lumenos-boot.img` still carries them and is **not bootable**. Install must substitute a valid
`boot.scr` carrying **this unit's `userdata` (#9) unique GUID** as `root=PARTUUID=…` (read live from
the target's GPT at install time — **never** hardcode a unit's GUID in this repo, and never copy one
from another unit), plus required firstboot settings, then **hash the final personalized bytes**
(the base/placeholder image hash does not verify what was written). Template: `kernel_addr=0x40480000`,
`fdt_addr=0x44480000`, `root=PARTUUID=<this #9 GUID> rw rootwait console=ttymxc1,115200`, `fatload
mmc 2:4` → `booti <kernel> - <fdt>` (`-` = no initramfs; not yet the immutable chooser). Keep
WIFI_SSID/PASSWORD out of logs and shared manifests.

## Order & persistence (stock signed U-Boot unchanged)

1. **A — plan:** resolve immutable identity (board/HW0/size, GPT GUIDs + the anomaly), complete
   backups, approved payloads, personalized #4, current env record + protected-region before-hashes;
   preflight firmware-extraction inputs; close writer/recovery gates. No auto mount/fsck/GPT repair.
2. **B — write #9** ext4 prefix; require exact transfer + durable completion + independent readback
   hash of *that prefix*. On any failure, stop (do not advance).
3. **C — write #4** personalized FAT16; durably complete + verify exact bytes and contents; confirm
   protected extents still equal the before-state.
4. **D — persistence is conditional.** On a reflash, read/verify the existing complete 4096-byte env record and the reviewed guarded `bootcmd`, retain its before-hash, and **do not rewrite it**. Keep GPT GUIDs and the `/boot.scr` entry path stable; replace the personalized script inside #4. A fresh rootfs also needs valid firstboot settings in #4: a previous firstboot may already have consumed/wiped them. A root-only write is not a complete pristine re-provisioning recipe.

   Only for a pristine/explicitly approved provisioning that needs a new entry, publish env **LAST**, after durable and independently verified #9/#4 receipts. Prior-art stock-UART path (illustrative, **not** the production guarded dispatcher):
   `setenv bootcmd 'mmc dev 2; fatload mmc 2:4 0x40800000 /boot.scr; source 0x40800000'` →
   `printenv` (verify exact) → `saveenv`. Env backend = MMC single-copy, 4096 B at HW0 `0x400000`
   (LBA `0x2000`), no redundancy; virgin record is all-zero/invalid-CRC. **Our RAM backup build is
   `ENV_IS_NOWHERE`/no-SAVEENV** and USB context can select fallback device 1 — so if the GUI has no
   stock UART channel, its alternative must be a **separately reviewed** offline env-record write to
   that exact extent (CRC32-LE + 4092 data bytes). Do **not** add an implicit `saveenv` to the RAM
   build.
5. **E — accept:** durable env completion, bounded readback/CRC/value check, then a cold-boot
   acceptance test. Do raw byte-acceptance checks *before* letting Linux firstboot run (after which
   prefixes legitimately change).

**Atomicity hazards remain:** an offline record avoids reliance on the RAM build's env backend but does not make a 4096-byte eMMC write atomic. Neither `saveenv` nor an offline 4096 B write is a proven atomic transaction;
readback doesn't remove the interruption window; a partially-installed unit may lose the Android
fallback. The semicolon-sequenced `bootcmd` can run `source`/`booti` on stale RAM after a failed
`fatload` — the reviewed flow uses a load-success-checked outer dispatcher and a **single physical-line AND-list** inside `boot.scr`, tested in the stock parser. Newlines are not a substitute for `&&`: the stock script parser can continue after a failed load. Preserve the accepted existing guarded env on this unit; do not re-create it from a terse prose example. Stable cross-power-loss recovery is exactly the open **G1** gate. The UMS
SYNCHRONIZE-CACHE/fsync stubs from the restore handoff must be fixed in the writable firmware.

## AVB / verity — what this path actually checks

Boot flow: `ROM HAB → unchanged signed SPL/ATF/TEE/U-Boot → saved env → fatload boot.scr → source →
fatload Image+DTB → booti → Linux ext4 root #9`. It does **not** invoke Android `boota`/libavb on the
new FAT or ext4. Kernel `CONFIG_DM_VERITY` is unset; bootargs are plain ext4 `root=PARTUUID`. So the
selected Linux path needs **no** matching vbmeta digest or verity tree. Verified against the staged
stock U-Boot (`booti` @ `0x40209974`, `source` @ `0x40208b38`): the `booti` body has no extra
authenticate call between setup and relocation. Caveats: keeping `vbmeta_b` doesn't keep Android slot
B valid (boot_b is now FAT16); rootfs write destroys Android userdata; HAB still authenticates the
*original* signed chain — **this recipe does not give authenticated LumenOS boot** (script CRCs are
corruption checks, not authorization).

## Minimal write primitive (and its gates)

A dedicated Install op consuming an **immutable** `VerifiedInstallPlan` — not a front-end offset/length
and not a loosened whole-device restore:

```
write_verified_partition_image(
    lease:  VerifiedHw0DeviceLease,
    target: enum { RootfsUserdata9, BootFat4 },
    source: VerifiedImmutableRawImage,
) -> VerifiedRangeReceipt
```

`target` resolves to one checked GPT entry (number+name+type+unique-GUID+geometry); source
length/hash known before writing; destination begins at partition-relative 0. #9 permits only the
approved prefix ≤ 6,274,678,784 B; #4 requires the exact 67,108,864 B personalized image. The 4 KiB
env write is a **separate** final-phase capability gated on durable #9/#4 receipts + the env
before-state digest. Requirements: bind one HW0 fd through validate→write→flush→readback (no
drop/reopen; cancellation must not release exclusion mid-write); read GPT without repair + bound all
arithmetic + CRC/entry checks; anchor allowed filenames/roles/hashes (reject traversal/symlink/decoy);
checked u64 I/O (#9 starts past 4 GiB), 512 B alignment, no implicit padding / zero-skip / cross-
boundary chunks; no partition-table writer / growpart / wipefs / discard / format / AVB-disable /
resize in the host primitive (build filesystems offline); real media durability + receipts; a run
that reaches 100 % bytes is **not** "installed" without durable+verified completion.

**Tests required before arming:** source/manifest/GPT adversarial cases, 4 GiB crossing, exact
first/last/one-over sector per range, zero/short/oversize payloads, changed source, wrong device,
cancellation/concurrency, disconnect, flush failure, interruption during each phase incl. env — on
the **actual** U-Boot/MMC path and cold-power persistence on an **equivalent sacrificial target**.

## Relationship to the rest of the project
- Images and how they're built: [`lumenos-build.md`](lumenos-build.md).
- Whole-device restore (return-to-stock) + its host-code review: `lemonshatter/docs/restore-path-scope.md`.
- Recovery/no-brick gates (G1–G4): `agent-mail/stock-restore-review-20261204/final-gates-and-offline-env.txt`.
