# Manual stock recovery (SDP) — printed steps for test day 2026-12-10

Use this **only** if the Mirror can't be brought back by the GUI (for example, LumenOS hangs at first boot after the
root worker has exited). The **operator decides** to run it. Every step that writes runs on snowcrash, by the user,
by hand. Claude never runs this.

**Verified at 08:0x on 2026-12-10:** snowcrash `~/lulumirror-build/artifacts-restore-user/MANIFEST.sha256` is 6/6 OK, and
`uuu` 1.5.243 is installed. The backup user-area image re-hashed to `436043f9…6373f` (15,678,308,352 B) on snowcrash; for
zeus and QNAP, see the go/no-go report. boot0 `43f7533c…fb49e` and boot1 `c5c3f246…08bf00` also re-hashed on snowcrash.

**Never write boot0, boot1, RPMB or fuses.** Only the user area is restored.

1. **Enter recovery (SDP) mode.** Unplug the Mirror's power. Hold **PROG**, plug the power back in while holding it,
   then release. The green LED stays **off** in SDP mode. On snowcrash, `lsusb` should show the NXP SDP device.
2. **RAM-boot the writable U-Boot.** This writes nothing to the eMMC:
   ```
   cd ~/lulumirror-build/artifacts-restore-user && sudo ./ram-boot.sh
   ```
   On success it prints the exposed disk, for example `/dev/sdX` (~14.6 G). On failure, go back to step 1.
3. **Check it is the Mirror.** Run `sudo blockdev --getsize64 /dev/sdX`. It must print exactly **15678308352**. If it
   doesn't, **stop**.
4. **Write the verified backup** (about 40 min at ~6.8 MB/s; don't unplug):
   ```
   sudo dd if=~/mirror-backups/mirror-user-1796417116.img of=/dev/sdX bs=4M conv=fsync status=progress
   ```
5. **Verify the write** (read-back):
   ```
   sudo head -c 15678308352 /dev/sdX | sha256sum
   ```
   It must print `436043f95957c082840a49c7549567d3ce8675d3fc53240ef33020b3dcc6373f`. If it doesn't, repeat step 4.
   Don't power-cycle into a mismatched image.
6. **Boot normally.** Unplug the power, then plug it back in **without** holding PROG. Stock Android should boot.

If step 2 or 4 fails twice, stop and leave the Mirror unpowered. The backups are untouched in three places: snowcrash
`~/mirror-backups/`, zeus `/fast-pool/home-ril3y/mirror-emmc-backups/`, and QNAP `/mnt/user/mybackups/mirror-emmc-backups/`.
