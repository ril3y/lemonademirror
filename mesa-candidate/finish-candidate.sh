#!/usr/bin/env bash
# HOST BUILD CHROOT ONLY: finish verification/audit/packaging of an EXISTING build.
# Does NOT configure, compile, install Mesa, or access any target/GPU/raw device.
# finish-candidate.sh EXISTING_WORK_DIR
set -eu
set -o pipefail
[[ $# == 1 && $(dpkg --print-architecture) == arm64 ]] || exit 2
mesa_work=$(realpath -e -- "$1")
mesa_script_dir=$(dirname -- "$(realpath -e -- "$0")")
mesa_prefix=/home/mirror/mesa-candidates/mesa-26.3.1-nv12-r1
mesa_stage=$mesa_work/stage
mesa_payload=$mesa_stage$mesa_prefix
[[ -d $mesa_payload && ! -e $mesa_payload/review ]] || exit 2
mesa_archive=$mesa_work/mesa-26.3.1-nv12-r1.arm64.tar.xz
[[ ! -e $mesa_archive ]] || exit 2
for mesa_meta in INPUTS.sha256 build-options.json build-dependencies.json scanner-selection.txt; do
    [[ -f $mesa_work/$mesa_meta ]] || exit 2
done
# This checks actual symbols/linkage/options, not strings or stale DRI aliases.
mesa_check=$(python3 "$mesa_script_dir/verify-layout.py" "$mesa_payload" "$mesa_work/build-options.json")
mkdir "$mesa_payload/review"
printf '%s\n' "$mesa_check" >"$mesa_payload/review/layout-check.json"
cp "$mesa_work/INPUTS.sha256" "$mesa_work/build-options.json" \
    "$mesa_work/build-dependencies.json" "$mesa_work/scanner-selection.txt" "$mesa_payload/review/"
cp "$mesa_script_dir/finish-candidate.sh" "$mesa_script_dir/verify-layout.py" "$mesa_payload/review/"
dpkg-query -W >"$mesa_payload/review/builder-packages.txt"
cp "$mesa_work/build/meson-logs/meson-log.txt" "$mesa_payload/review/"
find "$mesa_payload" -type l -printf '%P -> %l\n' >"$mesa_payload/review/symlinks.txt"
while IFS= read -r -d '' mesa_elf; do
    if [[ $(head -c 4 "$mesa_elf") == $'\x7fELF' ]]; then
        readelf -h -d -V "$mesa_elf"
        env LD_LIBRARY_PATH="$mesa_payload/lib" ldd -v "$mesa_elf"
    fi
done < <(find "$mesa_payload/lib" -type f -print0) >"$mesa_payload/review/elf-abi.txt"
if grep -F 'not found' "$mesa_payload/review/elf-abi.txt"; then
    printf 'Unresolved builder dependency; do not release candidate.\n' >&2
    exit 3
fi
(cd -- "$mesa_payload" && find . -type f ! -name SHA256SUMS -print0 | \
    sort -z | xargs -0 sha256sum >SHA256SUMS)
tar -C "$mesa_stage" -cJf "$mesa_archive" "${mesa_prefix#/}"
sha256sum "$mesa_archive"
printf 'Build staged; target ABI/runtime review still required. Payload: %s\n' "$mesa_payload"
