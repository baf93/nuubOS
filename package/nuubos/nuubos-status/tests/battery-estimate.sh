#!/bin/sh
# Host test: the voltage-based battery percentage (src/battery-estimate.h),
# cases in battery-estimate.c. Run: sh package/nuubos/nuubos-status/tests/battery-estimate.sh
HERE="$(cd "$(dirname "$0")" && pwd)"
T="$(mktemp -d)"
trap 'rm -rf "$T"' EXIT
cc -std=c11 -Wall -Wextra -Werror -o "$T/be" "$HERE/battery-estimate.c" && "$T/be"
