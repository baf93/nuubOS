#!/usr/bin/env bash
# Builds the console-side test tools (tests/qa/device) with the Buildroot
# cross compiler inside nuubos-dev:0.5, into .cache/nuubos/. Run from the repo.
set -u
cd "$(dirname "$0")/../../.."
docker run --rm --user "$(id -u):$(id -g)" -v "$PWD:/workspace" -w /workspace nuubos-dev:0.5 \
    output/h700/host/bin/aarch64-buildroot-linux-gnu-gcc -O2 -Wall -Wextra -o .cache/nuubos/qa-sock tests/qa/device/qa-sock.c
docker run --rm --user "$(id -u):$(id -g)" -v "$PWD:/workspace" -w /workspace nuubos-dev:0.5 \
    output/h700/host/bin/aarch64-buildroot-linux-gnu-gcc -O2 -Wall -Wextra -o .cache/nuubos/evdev-press tests/qa/device/evdev-press.c
docker run --rm --user "$(id -u):$(id -g)" -v "$PWD:/workspace" -w /workspace nuubos-dev:0.5 \
    output/h700/host/bin/aarch64-buildroot-linux-gnu-gcc -O2 -Wall -Wextra -o .cache/nuubos/netplay-host tests/qa/device/netplay-host.c
docker run --rm --user "$(id -u):$(id -g)" -v "$PWD:/workspace" -w /workspace nuubos-dev:0.5 \
    output/h700/host/bin/aarch64-buildroot-linux-gnu-gcc -O2 -Wall -Wextra -o .cache/nuubos/core-probe tests/qa/device/core-probe.c -ldl
for t in uinput-nav drm-grab; do
    extra=""; [ "$t" = drm-grab ] && extra="-I/workspace/output/h700/staging/usr/include/libdrm"
    docker run --rm --user "$(id -u):$(id -g)" -v "$PWD:/workspace" -w /workspace nuubos-dev:0.5 \
        output/h700/host/bin/aarch64-buildroot-linux-gnu-gcc -O2 $extra -o ".cache/nuubos/$t" "tools/$t/$t.c" $([ "$t" = drm-grab ] && echo -ldrm)
done
docker run --rm --user "$(id -u):$(id -g)" -v "$PWD:/workspace" -w /workspace nuubos-dev:0.5 \
    output/h700/host/bin/aarch64-buildroot-linux-gnu-gcc -O2 -Wall -Wextra -I/workspace/output/h700/staging/usr/include/libdrm \
    -o .cache/nuubos/latency-probe tools/latency/latency-probe.c -ldrm -lasound
# gl-* (EMU-22) and core-tilt (EMU-23), from birdOS.
for t in gl-upload gl-block-pixels gl-discard-pixels core-tilt; do
    extra=""; [ "$t" = gl-discard-pixels ] && extra="-lEGL -lGLESv2"
    [ "$t" = core-tilt ] && extra="-Ioutput/h700/build/retroarch-1.22.2/libretro-common/include"
    docker run --rm --user "$(id -u):$(id -g)" -v "$PWD:/workspace" -w /workspace nuubos-dev:0.5 \
        output/h700/host/bin/aarch64-buildroot-linux-gnu-gcc -O2 -o ".cache/nuubos/$t" "tests/qa/device/$t.c" $extra -ldl -lm
done
# qa-gl (PORT-5): 64 bit here, 32 bit below.
docker run --rm --user "$(id -u):$(id -g)" -v "$PWD:/workspace" -w /workspace nuubos-dev:0.5 \
    output/h700/host/bin/aarch64-buildroot-linux-gnu-gcc -O2 -Wall -Wextra -o .cache/nuubos/qa-gl tests/qa/device/qa-gl.c -ldl
# qa-armhf (PORT-2): a 32-bit ARM program for the downloadable 32-bit
# runtime; its cross compiler is installed in this throw-away container only.
docker run --rm -v "$PWD:/workspace" -w /workspace nuubos-dev:0.5 sh -c \
    'apt-get update -qq && apt-get install -y -qq gcc-arm-linux-gnueabihf >/dev/null &&
     arm-linux-gnueabihf-gcc -O2 -Wall -Wextra -o .cache/nuubos/qa-armhf tests/qa/device/qa-armhf.c -ldl &&
     arm-linux-gnueabihf-gcc -O2 -Wall -Wextra -o .cache/nuubos/qa-gl32 tests/qa/device/qa-gl.c -ldl &&
     chown '"$(id -u):$(id -g)"' .cache/nuubos/qa-armhf .cache/nuubos/qa-gl32'
