#!/usr/bin/env bash
# nuubOS build environment on macOS (Apple Silicon or Intel) with Docker
# Desktop. See docs/technical/building.md "Building on macOS".
#
#   ./scripts/dev-mac.sh                 shell in the container
#   ./scripts/dev-mac.sh ./scripts/compile.sh [targets]
#   ./scripts/dev-mac.sh --export        copy output/h700/images to ./images-out
#
# Why not the Linux way: macOS file systems are case-insensitive (the kernel
# and Buildroot need case-sensitive names) and bind mounts are slow. So the
# source tree is bind-mounted, but output/, dl/, the caches and the
# container's home live in Docker volumes (ext4 inside Docker's VM).
set -u

ROOT="$(cd "$(dirname "$0")/.." && pwd)"
IMAGE=nuubos-dev:0.5
VOLS="nuubos-output:/workspace/output nuubos-dl:/workspace/dl nuubos-cache:/workspace/.cache nuubos-home:/workspace/.docker-home"

case "$(uname -s)" in Darwin) ;; *) echo "This script is for macOS; on Linux use ./scripts/dev.sh" >&2; exit 2 ;; esac
command -v docker >/dev/null 2>&1 || { echo "Docker Desktop is not installed (https://www.docker.com/products/docker-desktop/)" >&2; exit 2; }
docker info >/dev/null 2>&1 || { echo "Docker Desktop is not running" >&2; exit 2; }

# Resources of Docker's VM: the first build needs ~16 GB RAM and ~100 GB disk.
mem=$(docker info --format '{{.MemTotal}}' 2>/dev/null || echo 0)
if [ "$mem" -lt 12000000000 ]; then
    echo "WARNING: Docker Desktop has $((mem / 1073741824)) GB of memory; set at least 16 GB"
    echo "         (Settings > Resources) or the build of Mesa/Qt/RetroArch may fail."
fi

case "$(uname -m)" in arm64) PLATFORM=linux/arm64 ;; *) PLATFORM=linux/amd64 ;; esac

echo "===== BUILD DEVELOPMENT CONTAINER ($PLATFORM) ====="
docker build --platform "$PLATFORM" -t "$IMAGE" -f "$ROOT/docker/development/Dockerfile" "$ROOT/docker/development" || {
    echo "[FAIL] Development container build failed"; exit 1; }

args=()
for v in $VOLS; do args+=(-v "$v"); done

# Volumes start owned by root: hand them to the container user once.
docker run --rm --platform "$PLATFORM" -u 0 "${args[@]}" "$IMAGE" \
    sh -c 'chown builder:builder /workspace/output /workspace/dl /workspace/.cache /workspace/.docker-home && mkdir -p /workspace/.cache/nuubos/buildroot-ccache && chown -R builder:builder /workspace/.cache/nuubos'

run() {
    docker run --rm "$@" --platform "$PLATFORM" -u builder \
        -e HOME=/workspace/.docker-home -e BR2_DL_DIR=/workspace/dl \
        -e BR2_CCACHE_DIR=/workspace/.cache/nuubos/buildroot-ccache \
        -v "$ROOT:/workspace:delegated" "${args[@]}" -w /workspace "$IMAGE"
}

if [ "${1:-}" = "--export" ]; then
    mkdir -p "$ROOT/images-out"
    docker run --rm --platform "$PLATFORM" -u 0 -v nuubos-output:/out:ro -v "$ROOT/images-out:/dst" "$IMAGE" \
        sh -c 'cp -v /out/h700/images/*.img /out/h700/images/rootfs.ext4 /dst/ 2>/dev/null; ls -la /dst'
    exit 0
fi

if [ $# -eq 0 ]; then
    echo "===== ENTER DEVELOPMENT CONTAINER ====="
    run -it bash
else
    run -t "$@"
fi
