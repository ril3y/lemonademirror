#!/usr/bin/env bash
# NETWORKED PREPARATION on dev host only; not part of the offline build.
# fetch-inputs.sh NEW_INPUT_DIR PATH_TO_REVIEWED_91675_PATCH
set -eu
set -o pipefail
[[ $# == 2 ]] || exit 2
mesa_fetch_out=$1
mesa_fetch_patch=$(realpath -e -- "$2")
[[ $mesa_fetch_out == /* && ! -e $mesa_fetch_out ]] || exit 2
mkdir -- "$mesa_fetch_out"
curl --fail --location --max-time 300 --output "$mesa_fetch_out/mesa-26.3.1.tar.xz" \
    https://archive.mesa3d.org/mesa-26.3.1.tar.xz
curl --fail --location --max-time 120 --output "$mesa_fetch_out/wayland-1.25.0.tar.xz" \
    https://gitlab.freedesktop.org/wayland/wayland/-/releases/1.25.0/downloads/wayland-1.25.0.tar.xz
curl --fail --location --max-time 120 --output "$mesa_fetch_out/wayland-protocols-1.49.tar.xz" \
    https://gitlab.freedesktop.org/wayland/wayland-protocols/-/releases/1.49/downloads/wayland-protocols-1.49.tar.xz
cp -- "$mesa_fetch_patch" "$mesa_fetch_out/91675a984a-yuv-tiler-reset.patch"
cat >"$mesa_fetch_out/INPUTS.sha256" <<'PINS'
4e4e438eac7b840a9383988cbb7c08dad8041da544b9319fc26d319fa7348961  mesa-26.3.1.tar.xz
c065f040afdff3177680600f249727e41a1afc22fccf27222f15f5306faa1f03  wayland-1.25.0.tar.xz
ec4c8f74942d6dff7ace8b4ce4764f0ef9ff618a935d974ea77edee2ad240b14  wayland-protocols-1.49.tar.xz
a17c9cc778cf6323a5e213d2e34f043676542902ac8bbb73dd23565a3b2c96cc  91675a984a-yuv-tiler-reset.patch
PINS
(cd -- "$mesa_fetch_out" && sha256sum --check --strict INPUTS.sha256)
printf 'Verified input set: %s\n' "$mesa_fetch_out"
