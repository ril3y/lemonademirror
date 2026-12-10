# Pre-flight readiness: before PROG mode → lemonshatter restore → shatter

**Goal (user, 2026-12-09):** double-check everything *before* the Mirror goes into PROG/SDP mode and
lemonshatter, by itself from the GUI, (1) restores the unit to factory and then (2) writes ("shatters")
LumenOS with every driver and blob working. Nothing in this file authorizes a device write.
Every write session needs the user's fresh OK with the user present.

Permission (user, 2026-12-09): read-only queries on the running Mirror are allowed without asking.
Writes, SDP/UMS, reboot, package installs and config changes are not.

## 1. Live-unit findings (read-only SSH, 2026-12-09 17:1x, boot_id 0e5bda0e…)

The unit has been up since **2026-12-05 17:14**. It runs the *hand-assembled* Dec 5/6 state on kernel
`6.18.60-dirty`. It is not a cold-booted managed image. Some per-unit files were added **after** that boot.
So several ✅ rows in [STATUS.md](STATUS.md) are not proven at a clean cold boot:

| Area | What the current boot's kernel log shows | Consequence for the image / acceptance |
|---|---|---|
| **Sound (D4)** | At boot (7.59 s): `Direct firmware load for tas5805m_dsp_tweeters.bin / woofers.bin failed -2`, so both amps' probe failed. The DSP files were copied in at **17:59** (45 min after boot), and the amps were re-probed by hand at uptime 2685 s. That was followed by `ASoC error (-22) at __soc_pcm_hw_params()` ×8 and `DAC IN overwritten`. | Per-unit DSP files **must be in the rootfs before first boot** (lemonshatter composes them in). Acceptance must show both amps probed **at boot** with no ASoC errors, plus an audible tone on L and R. Today's state does **not** prove this. |
| **Bluetooth (D7)** | `BCM4345C0 (003.001.025) build 0000`, then `BCM: firmware Patch file not found`, tried `brcm/BCM4345C0.lululemon,mirror-v1.1.hcd`, `brcm/BCM4345C0.hcd`, `brcm/BCM.*`. The file `/lib/firmware/brcm/BCM4345C0.hcd` (58514 B, image-epoch mtime) **is present now**. hci0 is UP RUNNING on **ROM firmware, unpatched**. | Open question: why the patch didn't load although the file exists (timing? path? load mechanism?). Acceptance must require a successful patch-load line for the current boot, plus `hci0` UP and an LE scan with results. |
| **Wi-Fi (D6)** | brcmfmac uses `brcm/brcmfmac43455-sdio` for BCM4345/6. The board-specific `.lululemon,mirror-v1.1.bin` is absent, so it falls back to the generic file (fine). Firmware `7.45.214 (9c83742 CY)` loaded. `regulatory.db` is missing (-2). Ten `set chanspec … fail, reason -52` lines appear. | Add `wireless-regdb` (regulatory.db) to the image. Treat chanspec failures as a check item. Note: `iw` and `ethtool` are **missing** on the unit and in the image package sets. |
| **GPU** | etnaviv GC600 rev 4653 @38000000 and GC520 rev 5341 @38008000 bound. | OK. |
| **VPU** | hantro G1 → /dev/video1, G2 → /dev/video2. | OK. |
| **Camera** | ov5640 bound; /dev/video0, /dev/video10 (camhub loopback); camhub active. | OK. |
| **"LED"** | The only LED class is `disp-ble-en`, the display-enable GPIO and not a status LED. | Acceptance checks the line and asks the user to confirm the display is lit. Never blink it. |
| **sudo** | `sudo -n` works on the **hand-assembled unit** (NOPASSWD). The generic image grants no NOPASSWD. | lemonshatter acceptance uses `sudo -S` with the password it provisioned (decided 2026-12-09). Don't assume NOPASSWD. |
| Tools present on unit | hciconfig, hcitool, btmgmt, bluetoothctl, speaker-test, aplay, arecord, modetest, eglinfo, gst-inspect/launch, media-ctl, v4l2-ctl, evtest | The image's mandatory diagnostics set must include these, plus `iw` and `wireless-regdb`. |


## 1b. Supervised reboot result (user-approved, 2026-12-09 17:19, boot_id 010b1f93…)

All per-unit files were present before this reboot. Results:

- **Bluetooth: FIXED at boot.** The log shows `BCM4345C0 'brcm/BCM4345C0.hcd' Patch`, then `BCM4345C0 Murata Type-1MW UART 37.4 MHz BT 5.0`. hci0 is UP RUNNING. The Dec 5 failure happened because the file was absent at that boot.
- **Amps: both probed with DSP at boot** (no firmware -2). `speaker-test` played Front Left, then Front Right, and the **user heard both channels**.
- **Audio error flood (cosmetic, but visible on the panel):** 120× `ASoC error (-22)` + 60× `fsl-sai … channel not supported`. These come from PipeWire probing unsupported formats/channel counts before falling back. The amps take S16 2ch only (STATUS D4). Image fix: pin PipeWire/ALSA to S16_LE 2ch.
- **NEW kernel oops:** `synchronous external abort` in `caam_probe` (udev-worker, kernel tainted M). The likely cause is the CAAM job rings being owned by the secure world (OP-TEE also fails -22). Image fix: blacklist/disable `caam` in the DT/modprobe config. It wasn't found in earlier saved logs.
- **Errors visible on the screen:** console loglevel is 15 and `console=tty0`, and the hand-assembled unit's `lumenos-kiosk.service` is **disabled at boot** (it was always hand-started). So after any reboot the panel shows raw kernel messages. Image fix: `quiet loglevel=3` and the managed kiosk enabled at boot (the managed image already uses managed Weston/Cog).
- **Running kernel is the legacy `6.18.60-dirty #5`, CMA 128 MiB**, not the source-built CMA256 kernel. The GC520 product runtime `/opt/lumenos/gc520` is **not installed** on this unit. The 60fps work exists only as hand-run experiment dirs in `/home/mirror/gc520-*`. The first lemonshatter-written image is the first boot of CMA256 + the packaged GC520 runtime, so acceptance must run the GC520 player, not just check that etnaviv bound.
- Wi-Fi unchanged: connected, regulatory.db missing, chanspec -52 ×10. Camera: CSI `Lost Frame Start`/CRC events at boot (watch item).

Image to-do added from this: enable the kiosk at boot, `quiet loglevel=3`, pin PipeWire to S16 2ch, disable `caam`, add `wireless-regdb` + `iw`.


## 1c. Our kernel vs the running kernel (offline diff, 2026-12-09) and the kexec hang

A RAM-only `kexec` into our `6.18.60-lumenos-cma256` hung right after `reboot: Restarting system with kexec`. Nothing was written; a power cycle restored the old kernel.

Offline comparison of the running kernel (`/proc/config.gz`, `/sys/firmware/fdt`) with ours:
- **Kernel config:** effectively identical. The only real deltas are CMA 32→256 (the DT overrides it anyway), `CONFIG_I2C_MUX_PCA954x` y→n, and the newer compiler (GCC 14.2 Debian vs 13.3 Ubuntu, with RELR). `CONFIG_BT_LE` is **not set in both**, so BLE is equally missing in the running kernel (fix pending).
- **Device tree:** identical except CMA 128→256 MiB **and the fixups U-Boot adds at boot:** the `memory` node trimmed to `0x7e000000` (2 GiB minus 32 MiB), `reserved-memory` `optee_core@0xbe000000` (28 MiB) + `optee_shm@0xbfc00000` (4 MiB) `no-map`, a `firmware/optee` node, `serial-number`, and `chosen/bootargs`.
- **Most likely cause of the hang:** kexec passed our *raw* DTB, without U-Boot's OP-TEE carve-out, so the new kernel treated the TrustZone-owned top 32 MiB as normal RAM. Touching secure memory gives an external abort/hang. A normal U-Boot boot (the path lemonshatter installs) applies these fixups, as it does for the running kernel today.
- Retest: kexec with `ours-fixedup.dtb` (= our DTB + exactly those U-Boot fixups; sha256 `ae5390d8…`). Don't retry kexec with a raw DTB.
- **Retest result (18:16):** our kernel + `ours-fixedup.dtb` also hung at the same line.
- **Control test (18:21):** kexec into the **known-good running kernel** (`6.18.60-dirty #5`, the exact Image from boot_b, verified by build stamp) with the live `/sys/firmware/fdt` and no initrd **also hung** at `reboot: Restarting system with kexec`. Power cycle recovered it.
- **Conclusion: kexec does not work on this board/firmware stack at all** (likely ATF/OP-TEE PSCI CPU-off/handover or devices left running). The hang says **nothing** about our kernel. **Do not use kexec to test kernels on the Mirror.** Test our kernel through U-Boot instead: an SDP RAM-boot (uuu loads our Image/DTB/initrd to RAM, U-Boot `booti`, eMMC untouched), or its first real boot after the lemonshatter install (protected by the full checkpoint + restore).


## 1d. RAM-boot (SDP + test U-Boot) of our kernel, 2026-12-09

Harness: tools/ramboot-kernel-test (RAM-only; initrd locks mmcblk2 ro and uses a tmpfs overlay; U-Boot env nowhere/no saveenv).
- **SDPV of large payloads works** (41 MB Image in ~61 s, 20 MB initrd in ~30 s), **but the first 64 KB at 0x50000000 is overwritten after the upload** (cause unknown: SPL/ATF/U-Boot scratch). All other 4 MiB chunks of the kernel and initrd verified by in-RAM `hash -v sha256`. Workaround: fastboot-download the first 4 MiB and `cp.b` it back, then re-verify. **Always verify RAM payloads by hash before booti.**
- The NXP 2020.04 EVK U-Boot has **`CONFIG_SUPPORT_RAW_INITRD` off**, so `booti … addr:size` fails at once ("Fail 0.011s"). Workaround: put a 64-byte mkimage ramdisk header just before the initrd (0x57ffffc0) and pass that address (`iminfo` CRC OK). Future builds: enable SUPPORT_RAW_INITRD.
- The debug U-Boot (`bootcmd=fastboot 0`, UUU support, `hash -v`) allows driving each step over USB. NXP fastboot start-up only reads the GPT; eMMC write paths are only reached via lock/erase/reboot-bootloader commands, which we never send.
- **Result:** with all payloads verified, a `booti` attempt did not return (that does NOT prove handoff to Linux), and the Mirror never reached the network and Linux never took over the USB port within 3.5 min, with no panic=10 reboot. So it hangs early.
- **Not yet attributable to our kernel:** the known-good `6.18.60-dirty` has never been booted through this EVK U-Boot. The next step is a CONTROL run (`ramboot-kernel-test/control/control.uuu`: boot_b known-good Image + live fixed-up DTB, no initrd).
- **ROOT CAUSE (codex-mirror-2, reproduced offline with the pinned source + libfdt; confirmed by Claude in source):** the EVK U-Boot's `ft_add_optee_node` (arch/arm/mach-imx/dt_optee.c) fails if `/firmware/optee` already exists ("Could not create optee node", -1). `image_setup_linux` then fails and `boot_prep_linux` prints "FDT creation failed! hanging..." and calls `hang()` **before Linux entry**. Both DTBs we used already had that node: `ours-fixedup.dtb` and the live `/sys/firmware/fdt` control. **So neither kernel ever ran; both "hangs" are U-Boot hangs.** Fix: give U-Boot a DTB without the U-Boot-generated nodes (raw build DTB, or remove /firmware/optee + optee_core + optee_shm) and let U-Boot be the sole fixup owner. Next-run plan: agent-mail/mirror-ram-kernel-investigation-m2-20261209/REPORT.md. Never repeat a no-initrd rw-root control (a successful boot would mount the eMMC rw).
- **CONTROL RESULT (19:40):** the known-good `6.18.60-dirty #5` (boot_b Image, sha 97c5b8a8…, plus the live fixed-up DTB, no initrd), fully hash-verified in RAM, **also hangs identically** after `booti` through the EVK test U-Boot. At the time this looked like the SDP+EVK path couldn't boot Linux. **Superseded by the ROOT CAUSE above:** the duplicate OP-TEE DT node made U-Boot hang before Linux.
- **Earlier conclusion (now superseded for the RAM path):** neither kexec nor the EVK RAM U-Boot can pre-test kernels here without a serial console. Our kernel's config is effectively identical to the working kernel (§1c), and so is its DT apart from CMA 256 MiB. It will boot through the Mirror's own U-Boot + boot.scr (the path the working kernel uses). Its first real boot is the lemonshatter install, protected by the full checkpoint + restore. The EVK path stays useful for UMS (proven) and RAM inspection only.


## 1e. OUR KERNEL BOOTS: RAM-boot success (2026-12-09 22:07)

Procedure: codex-mirror-2's staged plan (agent-mail/mirror-ram-kernel-investigation-m2-20261209), with booti via `ucmd` (not `acmd`).
1. 03a: SDP-load the debug fastboot U-Boot (e64ec565), our Image (fdf16bfb), the RO-lock initrd (90a0eed1) and ours-fixedup.dtb (ae5390d8).
2. 01: on a scratch copy of the fixed-up DTB, `fdt systemsetup` **fails** (duplicate-fixup cause **proven on board**). 02: `true` shows U-Boot still alive.
3. 03b: restore the first 4 MiB and verify the full Image, initrd and DTB hashes; place the 64-byte ramdisk header, `iminfo` OK.
4. Remove the U-Boot-generated nodes from the boot DTB. **Note: our DTB spells them `optee_core@0xbe000000` / `optee_shm@0xbfc00000` (U-Boot's own misc.c format is `%s@0x%llx`), plus `/firmware/optee`.**
5. Scratch-copy `fdt systemsetup` now **passes** and generates core be000000/1c00000 and shm bfc00000/400000, method smc, linaro,optee-tz. The boot DTB has no optee node.
6. 04: bootargs `… earlycon ignore_loglevel root=/dev/ram0 ro rdinit=/init panic=0 …`, then `ucmd booti 0x50000000 0x57ffffc0 0x4f000000`. **USB disconnected 2.2 s later (real handoff).** SSH up at 22:07:51.

Verified on `6.18.60-lumenos-cma256` (GCC 14.2/binutils 2.44, RELR), **eMMC untouched** (mmcblk2 and p9 ro=1, overlay root over ro,noload ext4):
- Display on glass (user-observed).
- Sound: L/R tone heard through both amps via `plughw:0,1`, DSP files loaded.
- BT: BCM4345C0 .hcd patch loaded, Murata BT 5.0, hci0 UP RUNNING. **BLE scan found 21–22 devices even with CONFIG_BT_LE off.**
- Wi-Fi associated (brcmfmac 7.45.214).
- GC600 rev 4653 + GC520 rev 5341 bound.
- G1/G2 VPU decoders, csi capture and Mirror-Camera present.
- **CmaTotal 262144 kB**. OP-TEE reservations present.
- Still present: the caam synchronous-external-abort oops (old rootfs; the image adds a caam module block). PipeWire in this test showed only Dummy Output (old userland plus RAM modules), so the direct ALSA tone worked.
- **Conclusion: the GCC 14.2 source-built kernel boots and drives the hardware. kexec and the first two RAM-boot "hangs" were never the kernel.**

## 2. Readiness checklist — all must be ✅ before PROG mode

### A. lemonshatter (the GUI must do everything; no terminal step)
- [ ] Native SDP RAM-boot engine with pinned role bundles (codex-mirror-2), with simulated wire/lineage fault tests.
- [ ] UMS claim with RUNBOOK §3 identity gates (iSerial == SoC UID `072d39aac2a35eb9`, port, 30621696 sectors, ro/nofs/noholders, fd + flock, diskseq).
- [ ] Restore executor = 1:1 translation of `RUNBOOK-ACCEPTED-M2-aa3cb069.md` (codex-mailbox), with fault tests.
- [ ] Install writer (#9 → #4 → env-last) at `d059879`+ (codex-mailbox; accepted by M2 at model scope) wired in.
- [ ] First-boot acceptance (27 probes, sudo -S, storage/disp-ble-en fixes) wired in.
- [ ] All Tauri commands registered: backup → restore → build blobs → install → acceptance.
- [ ] host_extent_trial fault tests made deterministic (serial gating / separate process phase).
- [ ] Full GUI dry run end-to-end against simulated device + ordinary-file targets, with evidence saved.
- [ ] Independent reviews: codex-mirror-2 ↔ codex-mailbox cross-review, plus Claude parity check against TASKING.md.

### B. Image (what lemonshatter writes)
- [ ] Per-unit DSP + Wi-Fi/BT firmware composed into the rootfs **before** first boot (verify in the composed image, offline).
- [ ] Root-cause the BT patch not loading at boot; fix it in the image.
- [ ] Root-cause the amp `hw_params -22` errors; confirm a clean probe path when the DSP is present at boot.
- [ ] Add `wireless-regdb`, `iw` and the mandatory diagnostics package set.
- [ ] Release published (GC520 provenance gate) and lemonshatter pin updated.

### C. Data safety (done 2026-12-09 unless noted)
- [x] Factory user image `436043f9…` + boot0 `43f7533c…` / boot1 `c5c3f246…` in 3 places (snowcrash, zeus ZFS, QNAP).
- [x] Proven console scripts + 4 RAM-boot bundles archived read-only: `/fast-pool/home-ril3y/mirror-proven-archive-20261209/`. Note: the Dec 5 `flash-mirror.py` differs from the repo copy.
- [x] Tags `pre-gui-device-integration-20261209` (lemonshatter @0cd097d, lumenos, codex-mailbox writer @d059879).
- [ ] Session checkpoint of the current LumenOS state (part of the restore flow; keep it, because the current unit is the only LumenOS ever proven on glass).

### D. Session
- [ ] User present: ~4–4.5 h restore + install + first-boot acceptance.
- [ ] Audible tone on the Mirror before any panel/video takeover.
- [ ] Mirror on snowcrash's USB; PROG1 button + power steps per lemonshatter guidance.

## 3. Optional pre-check that needs the user's OK (not a write, but a reboot)

A supervised **reboot of the current unit** would show whether the BT patch and the DSP now load at
cold boot (all files are present now). That separates "image/firstboot ordering bug" from "driver bug"
before we shatter. It needs the user's OK because it reboots the device.

### 1e-2. GC520 60 fps on our kernel (2026-12-09 22:2x, user watched: "that works")
- Same frozen visible-cadence-333 source, rebuilt with **only** device-identity pins changed: Weston peer PID 8462→1121, display node `/dev/dri/card1`→`card0` and DRM minor 1→0 (mxsfb/linux.c, mxsfb/execute.c, native-decoded/owner.c). Run via systemd-run with the original argv/env/timeout; camhub stopped for the run.
- **Result: state 7, exit 0, 333/333 presented, ZERO_COPY 333/333, 299/299 consecutive vblanks, mean 16.667 ms (59.999 Hz), min 16.277 / max 17.053 ms.**
- **CMA: 256 MiB pool, 0 "cma alloc failed" this boot** (the recurring 893-page warning is gone with CMA 256). CmaFree 235504 → 227124 kB.
- Evidence: agent-mail/gc520-ourkernel-cadence-20261209/.
- **IMAGE FINDING (must fix): DRM card numbering differs on our kernel.** lcdif/mxsfb = card0, etnaviv = card1 (the prebuilt has the reverse). `launch-kiosk.sh --drm-device=card1` makes Weston fail ("not a KMS device"). The GC520 tools hard-code card1/minor 1. Use `/dev/dri/by-path/platform-32e00000.lcdif-card` (Weston) and look nodes up by driver name, not by number.
- Also on this test boot: the LumenOS UI server on :8080 is not running (old rootfs, kiosk disabled), so Cog shows a white page.

### 1e-3. r2 candidate kernel RAM-boot (2026-12-09 22:57, user present)
- Kit: snowcrash ~/lumenos-flash/ramboot-kernel-test/r2 (host copy agent-mail/ramboot-r2-kit-20261209).
  - Image d71e8e53 (codex-mirror-2 c642c63).
  - initrd 8b6d6fc2 (0x13a9bd2), header cd7b6489. Hardened initrd-init: every step checked, plus RO readback via blockdev and sysfs before any mount.
  - The same 3 steps all passed. booti → USB gone at 2.2 s → SSH at 22:57:36.
- **6.18.60-lumenos-cma256-r2**: eMMC mmcblk2/p9 ro=1 (verified in the initrd and live). Overlay root. CmaTotal 262144 kB.
- Results:
  - **BT_LE=y and I2C_MUX_PCA954x=y confirmed** (/proc/config.gz). HCD patched, hci0 UP. btmgmt shows `le` + advertising supported. **BLE scan: 20 devices**.
  - Wi-Fi associated.
  - GC600 + GC520 bound. G1/G2 VPU and camera nodes present.
  - Both amps probed. L/R tones played.
- Still present (old rootfs): the caam synchronous-external-abort oops; ASoC -22 hw_params noise (40).
- **DRM numbering is NOT stable across boots/kernels:** on r2 lcdif=card1, etnaviv=card0 (the opposite of fdf16 earlier tonight). This confirms by-path/driver lookup is mandatory, not a renumbering.
- **GC520 60 fps on r2 (user watched: "looks good")**: visible-cadence-333 rebuilt with only the Weston PID pin changed (605). On r2 lcdif=card1, so the original card1/minor-1 pins applied unchanged. Result: state 7, 333/333 presented, ZERO_COPY 333/333, **299/299 consecutive vblanks, 60.006 Hz** (16.280–17.055 ms). **0 CMA alloc failures.** Evidence: agent-mail/gc520-ourkernel-cadence-20261209/gc520-r2.json. (A first attempt failed with ENOTCONN because of a stale build dir that still held PID 8462; it was clean-rebuilt.)
