#!/usr/bin/env bash
# Builds the console-side test tools (tests/qa/device) with the Buildroot
# cross compiler inside nuubos-dev:0.5, into .cache/nuubos/. Run from the repo.
set -u
cd "$(dirname "$0")/../../.."
docker run --rm --user "$(id -u):$(id -g)" -v "$PWD:/workspace" -w /workspace nuubos-dev:0.5 \
    output/h700/host/bin/aarch64-buildroot-linux-gnu-gcc -O2 -Wall -Wextra -o .cache/nuubos/qa-sock tests/qa/device/qa-sock.c
docker run --rm --user "$(id -u):$(id -g)" -v "$PWD:/workspace" -w /workspace nuubos-dev:0.5 \
    output/h700/host/bin/aarch64-buildroot-linux-gnu-gcc -O2 -Wall -Wextra -o .cache/nuubos/evdev-press tests/qa/device/evdev-press.c
for t in uinput-nav drm-grab; do
    extra=""; [ "$t" = drm-grab ] && extra="-I/workspace/output/h700/staging/usr/include/libdrm"
    docker run --rm --user "$(id -u):$(id -g)" -v "$PWD:/workspace" -w /workspace nuubos-dev:0.5 \
        output/h700/host/bin/aarch64-buildroot-linux-gnu-gcc -O2 $extra -o ".cache/nuubos/$t" "tools/$t/$t.c" $([ "$t" = drm-grab ] && echo -ldrm)
done
