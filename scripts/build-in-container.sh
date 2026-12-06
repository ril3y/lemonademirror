#!/usr/bin/env bash
# Run only after selecting a trusted checkout; image builds need chroot mounts.
set -euo pipefail
REPO="$(cd "$(dirname "$0")/.." && pwd)"
MODE=${1:-image}
shift || true
case "$MODE" in image|kernel|reproducibility|checks) ;; *) echo "unknown mode: $MODE" >&2; exit 2 ;; esac
BASE="$(python3 -c 'import json,sys; print(json.load(open(sys.argv[1]))["builder_base"])' "$REPO/build/locks/userspace.json")"
TAG=lumenos-build:locked
docker build --build-arg "BUILDER_BASE=$BASE" -f "$REPO/build/containers/system.Containerfile" -t "$TAG" "$REPO"
DOCKER_FLAGS=(--rm --mount "type=bind,src=$REPO,dst=/workspace" --workdir /workspace)
if [[ -n ${LUMENOS_MESA_ARCHIVE:-} ]]; then
    MESA_INPUT="$(realpath -e "$LUMENOS_MESA_ARCHIVE")"
    DOCKER_FLAGS+=(--mount "type=bind,src=$MESA_INPUT,dst=/inputs/mesa-candidate.tar.xz,readonly" \
        --env LUMENOS_MESA_ARCHIVE=/inputs/mesa-candidate.tar.xz)
fi
if [[ "$MODE" == image || "$MODE" == reproducibility ]]; then DOCKER_FLAGS+=(--privileged); fi
docker run "${DOCKER_FLAGS[@]}" "$TAG" bash scripts/build-system.sh --mode "$MODE" "$@"
