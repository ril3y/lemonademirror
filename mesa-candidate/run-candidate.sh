#!/usr/bin/env bash
# Runtime PROPOSAL. No install/service action. Use only with the reviewed bundle.
# run-candidate.sh /home/mirror/mesa-candidates/NAME COMMAND [ARGS...]
set -eu
set -o pipefail
[[ $# -ge 2 ]] || exit 2
mesa_prefix=$(realpath -e -- "$1")
shift
[[ $mesa_prefix =~ ^/home/mirror/mesa-candidates/[A-Za-z0-9._-]+$ ]] || exit 2
[[ -f $mesa_prefix/lib/libEGL_mesa.so.0 && -f $mesa_prefix/lib/libgbm.so.1 ]] || exit 2
[[ -f $mesa_prefix/share/glvnd/egl_vendor.d/50_mesa.json ]] || exit 2
[[ -f $mesa_prefix/lib/libgallium-26.3.1.so && -f $mesa_prefix/lib/gbm/dri_gbm.so ]] || exit 2
# Mesa internals all come from this ONE prefix; distro GLVND dispatch remains.
unset LD_PRELOAD MESA_LOADER_DRIVER_OVERRIDE GALLIUM_DRIVER
unset LIBGL_ALWAYS_SOFTWARE LIBGL_ALWAYS_INDIRECT MESA_GL_VERSION_OVERRIDE
unset MESA_GLES_VERSION_OVERRIDE EGL_PLATFORM GBM_BACKEND DRI_PRIME
unset LIBGL_DRIVERS_PATH
export LD_LIBRARY_PATH="$mesa_prefix/lib"
export __EGL_VENDOR_LIBRARY_FILENAMES="$mesa_prefix/share/glvnd/egl_vendor.d/50_mesa.json"
if [[ -d $mesa_prefix/lib/gbm ]]; then
    export GBM_BACKENDS_PATH="$mesa_prefix/lib/gbm"
else
    unset GBM_BACKENDS_PATH
fi
exec "$@"
