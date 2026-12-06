#!/usr/bin/env bash
# Run INSIDE a prepared arm64 Debian trixie build container on a DEV HOST.
# Container: --network=none, no /dev/dri or raw-device mounts, inputs read-only.
# build-offline.sh INPUT_DIR NEW_WORK_DIR
# It stages into WORK/stage, NEVER installs into /usr or the running Mirror.
set -eu
set -o pipefail
umask 022
[[ $# == 2 ]] || exit 2
[[ $(dpkg --print-architecture) == arm64 ]] || exit 2
mesa_inputs=$(realpath -e -- "$1")
mesa_work=$2
[[ $mesa_work == /* && ! -e $mesa_work ]] || exit 2
mkdir -- "$mesa_work"
mesa_work=$(realpath -e -- "$mesa_work")
mesa_prefix=/home/mirror/mesa-candidates/mesa-26.3.1-nv12-r1
mesa_tools=$mesa_work/build-tools
mesa_protocols=$mesa_work/protocol-data
mesa_system_path=$PATH
mesa_src=$mesa_work/mesa-26.3.1
mesa_stage=$mesa_work/stage
mesa_jobs=${MESA_BUILD_JOBS:-4}
[[ $mesa_jobs =~ ^[1-9][0-9]*$ ]] || exit 2
for mesa_tool in meson ninja pkg-config python3 git tar sha256sum readelf ldd; do
    command -v "$mesa_tool" >/dev/null || exit 2
done
# Native trixie build: use distro scanner/PC matching its runtime libraries.
# Reject inherited cross/private pkg-config lookup paths, not version checks.
unset PKG_CONFIG_PATH PKG_CONFIG_LIBDIR PKG_CONFIG_SYSROOT_DIR
pkg-config --print-errors --atleast-version=3 wayland-egl-backend
mesa_wayland_version=$(pkg-config --modversion wayland-client)
[[ $mesa_wayland_version == 1.23.1 ]] || exit 3
pkg-config --print-errors --exact-version="$mesa_wayland_version" wayland-scanner
mesa_system_scanner=$(pkg-config --variable=wayland_scanner wayland-scanner)
[[ $(realpath -e -- "$mesa_system_scanner") == /usr/bin/wayland-scanner ]] || exit 3
[[ $("$mesa_system_scanner" --version 2>&1) == "wayland-scanner $mesa_wayland_version" ]] || exit 3
[[ $(realpath -e -- "$(command -v wayland-scanner)") == /usr/bin/wayland-scanner ]] || exit 3
cat >"$mesa_work/INPUTS.sha256" <<'PINS'
4e4e438eac7b840a9383988cbb7c08dad8041da544b9319fc26d319fa7348961  mesa-26.3.1.tar.xz
c065f040afdff3177680600f249727e41a1afc22fccf27222f15f5306faa1f03  wayland-1.25.0.tar.xz
ec4c8f74942d6dff7ace8b4ce4764f0ef9ff618a935d974ea77edee2ad240b14  wayland-protocols-1.49.tar.xz
a17c9cc778cf6323a5e213d2e34f043676542902ac8bbb73dd23565a3b2c96cc  91675a984a-yuv-tiler-reset.patch
PINS
(cd -- "$mesa_inputs" && sha256sum --check --strict "$mesa_work/INPUTS.sha256")
for mesa_archive in mesa-26.3.1.tar.xz wayland-1.25.0.tar.xz wayland-protocols-1.49.tar.xz; do
    tar -xJf "$mesa_inputs/$mesa_archive" -C "$mesa_work"
done
[[ $(cat "$mesa_src/VERSION") == 26.3.1 ]] || exit 3
# Known upstream, ONE-LINE fix. Fail on missing/incompatible/already-applied patch.
git -C "$mesa_src" apply --check "$mesa_inputs/91675a984a-yuv-tiler-reset.patch"
git -C "$mesa_src" apply "$mesa_inputs/91675a984a-yuv-tiler-reset.patch"

# Host-only scanner: no libwayland runtime libraries built or installed here.
meson setup "$mesa_work/scanner-build" "$mesa_work/wayland-1.25.0" \
    --prefix="$mesa_tools" --libdir=lib --wrap-mode=nofallback \
    -Dlibraries=false -Dscanner=true -Dtests=false -Ddocumentation=false
meson compile -C "$mesa_work/scanner-build" -j "$mesa_jobs"
meson install -C "$mesa_work/scanner-build" --no-rebuild
# Both variables below are standard build-tool search paths; prepend only our tools.
export PATH="$mesa_tools/bin:$PATH"
export PKG_CONFIG_PATH="$mesa_tools/lib/pkgconfig:$mesa_tools/share/pkgconfig"
[[ $(wayland-scanner --version 2>&1) == *1.25.0* ]] || exit 3
meson setup "$mesa_work/protocols-build" "$mesa_work/wayland-protocols-1.49" \
    --prefix="$mesa_protocols" --libdir=lib --wrap-mode=nofallback -Dtests=false
meson compile -C "$mesa_work/protocols-build" -j "$mesa_jobs"
meson install -C "$mesa_work/protocols-build" --no-rebuild

# Mesa's Wayland module needs scanner EXACTLY matching wayland-client. Expose
# only protocol DATA metadata here; do not leak the private1.25 scanner PC/PATH.
export PATH="$mesa_system_path"
export PKG_CONFIG_PATH="$mesa_protocols/share/pkgconfig:$mesa_protocols/lib/pkgconfig"
pkg-config --print-errors --exact-version=1.49 wayland-protocols
pkg-config --print-errors --exact-version="$mesa_wayland_version" wayland-scanner
[[ $(pkg-config --variable=wayland_scanner wayland-scanner) == "$mesa_system_scanner" ]] || exit 3
[[ $(realpath -e -- "$(command -v wayland-scanner)") == /usr/bin/wayland-scanner ]] || exit 3
{
    printf 'wayland-client=%s\n' "$mesa_wayland_version"
    printf 'wayland-scanner=%s\n' "$(pkg-config --modversion wayland-scanner)"
    printf 'scanner=%s\n' "$mesa_system_scanner"
    printf 'scanner-pc-dir=%s\n' "$(pkg-config --variable=pcfiledir wayland-scanner)"
    printf 'protocols=%s\n' "$(pkg-config --modversion wayland-protocols)"
    printf 'protocols-pc-dir=%s\n' "$(pkg-config --variable=pcfiledir wayland-protocols)"
} >"$mesa_work/scanner-selection.txt"

# KMSRO is automatic for etnaviv in this release; 'kmsro' is NOT a driver option.
# Legacy EGL_WL_bind_wayland_display retained for Weston14 compatibility.
# No LLVM/Rust/Vulkan/software rasterizer or VA decoder is enabled.
meson setup "$mesa_work/build" "$mesa_src" \
    --prefix="$mesa_prefix" --libdir=lib --buildtype=release --wrap-mode=nofallback \
    -Db_lto=false -Dplatforms=wayland -Dgallium-drivers=etnaviv \
    '-Dvulkan-drivers=[]' -Dllvm=disabled -Dgallium-rusticl=false \
    -Dgallium-va=disabled '-Dvideo-codecs=[]' '-Dtools=[]' \
    -Dglx=disabled -Dglvnd=enabled -Degl=enabled -Dgbm=enabled \
    -Dgles1=disabled -Dgles2=enabled -Dopengl=true \
    -Dlegacy-wayland=bind-wayland-display -Dbuild-tests=false
meson introspect "$mesa_work/build" --buildoptions >"$mesa_work/build-options.json"
meson introspect "$mesa_work/build" --dependencies >"$mesa_work/build-dependencies.json"
meson compile -C "$mesa_work/build" -j "$mesa_jobs"
DESTDIR="$mesa_stage" meson install -C "$mesa_work/build" --no-rebuild
mesa_script_dir=$(dirname -- "$(realpath -e -- "$0")")
exec bash "$mesa_script_dir/finish-candidate.sh" "$mesa_work"
