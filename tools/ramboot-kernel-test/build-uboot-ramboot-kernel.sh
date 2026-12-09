#!/bin/bash
# RAM-boot KERNEL TEST U-Boot (no eMMC writes by design of the bootcmd).
# Same vendor rev + guard + direct-usb-boot patches as build-uboot-direct.sh, built in a
# PRIVATE COPY of the vendor tree so the proven tree/outputs are untouched.
# bootcmd: set bootargs, booti a kernel/initrd/dtb that uuu already placed in RAM via SDPV.
set -euo pipefail
B="$HOME/lulumirror-build"
SRC="$B/vendor/uboot-imx-android-10"
V="$B/vendor/uboot-imx-ramboot-test"
O="$B/out/uboot-ramboot-kernel"
CROSS=aarch64-linux-gnu-
GUARD="$B/mirror1.1/patches/uboot-evk-bootcommand-guard.patch"
DIRECT="$HOME/lulumirror-ref-patches/uboot-direct-ums-usb-boot.patch"
INITRD_SIZE="${1:?usage: $0 <initrd-size-bytes>}"
KADDR=0x50000000; RADDR=0x58000000; FADDR=0x4f000000
BOOTARGS='console=tty0 console=ttymxc1,115200 root=PARTUUID=57d2ab06-acdb-4f33-a26d-898475e696d6 rw rootwait fbcon=rotate:3 consoleblank=0 panic=10'
BOOTCMD="setenv bootargs '$BOOTARGS'; booti $KADDR $RADDR:$(printf '0x%x' "$INITRD_SIZE") $FADDR"
export ARCH=arm CROSS_COMPILE=$CROSS SOURCE_DATE_EPOCH=1606473267

if [ ! -d "$V" ]; then cp -a "$SRC" "$V"; fi
[ "$(git -C "$V" rev-parse HEAD)" = d26632454196662187c2562e404655fa88eea4cb ] || { echo "[!] wrong rev"; exit 1; }
for P in "$GUARD" "$DIRECT"; do
  if git -C "$V" apply --check "$P" 2>/dev/null; then git -C "$V" apply "$P"; echo "[+] applied $(basename $P)";
  elif git -C "$V" apply --reverse --check "$P" 2>/dev/null; then echo "[=] already $(basename $P)";
  else echo "[!] conflict $P"; exit 1; fi
done

rm -rf "$O"; mkdir -p "$O"
make -C "$V" O="$O" imx8mm_evk_defconfig >/dev/null
python3 -I "$B/mirror1.1/scripts/configure-uboot-research.py" "$O/.config" backup-ums-direct
python3 -I - "$O/.config" "$BOOTCMD" <<'PY'
import sys
p,cmd=sys.argv[1],sys.argv[2]
esc=cmd.replace('\\','\\\\').replace('"','\\"')
L=[l for l in open(p).read().splitlines() if not l.startswith('CONFIG_BOOTCOMMAND=')]
L.append(f'CONFIG_BOOTCOMMAND="{esc}"')
open(p,'w').write('\n'.join(L)+'\n')
PY
make -C "$V" O="$O" olddefconfig >/dev/null
make -C "$V" O="$O" -j"$(nproc)" u-boot.bin >/dev/null 2>&1

echo "=== verify ==="
strings -a "$O/u-boot.bin" | grep -Fx "bootcmd=$BOOTCMD" >/dev/null && echo "[+] bootcmd = $BOOTCMD" || { echo "[!] bootcmd mismatch"; strings -a "$O/u-boot.bin" | grep '^bootcmd='; exit 1; }
if strings -a "$O/u-boot.bin" | grep -Eq 'Boot from USB for (uuu|mfgtools)|Run bootcmd_mfg:'; then echo "[!] USB-boot override present"; exit 1; else echo "[+] USB-boot override bypassed"; fi
grep -E '^CONFIG_(CMD_BOOTI|ENV_IS_NOWHERE|BOOTDELAY|HUSH_PARSER)=' "$O/.config"
grep -E '^# CONFIG_CMD_SAVEENV' "$O/.config"
ls -l "$O/u-boot.bin"; sha256sum "$O/u-boot.bin"
