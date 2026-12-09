# RAM-boot test of our kernel (no eMMC writes)

`kexec` is unusable on the Mirror (see docs/mirror-preflight-readiness.md §1c). This is how we boot **our**
kernel for testing through U-Boot, entirely from RAM:

1. Mirror in SDP/PROG mode on snowcrash.
2. `sudo ~/lumenos-flash/ramboot-kernel-test/ramboot-kernel.sh`. uuu sends the proven signed SPL, ATF, TEE,
   U-Boot control DTB, and shim (byte-identical to `artifacts-restore-user`), plus this test U-Boot, our `Image`,
   `kernel.dtb` (our DTB with U-Boot's OP-TEE fixups) and `initrd.gz`.
3. Test U-Boot (`build-uboot-ramboot-kernel.sh <initrd-size>`) is: same vendor rev d2663245 with the guard +
   direct-USB-boot patches; env nowhere; no saveenv; `bootcmd = setenv bootargs …panic=10; booti 0x50000000
   0x58000000:<size> 0x4f000000`. The initrd size is baked in, so **rebuild U-Boot whenever initrd.gz changes**.
4. `initrd-init` sets `blockdev --setro` on mmcblk2 and p9, mounts p9 `ro,noload`, and puts a tmpfs overlay on top.
   It copies our modules into the overlay and `switch_root`s into the existing userland. All changes stay in RAM.
5. Check from zeus: `ssh mirror@<ip> uname -r` → `6.18.60-lumenos-cma256`. A power cycle returns to the
   installed system. `panic=10` makes a kernel panic reboot to the installed system by itself.

Swap in a rebuilt kernel by replacing Image/kernel.dtb/initrd modules, re-applying the OP-TEE fixups to the DTB
(memory 0x7e000000, optee_core@0xbe000000, optee_shm@0xbfc00000 no-map, firmware/optee node), then rebuilding U-Boot.
