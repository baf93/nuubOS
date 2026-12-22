#!/bin/sh
# Host test: the self-learning battery curve (src/battery-learn.h).
# Run: sh package/nuubos/nuubos-status/tests/battery-learn.sh [battery.csv]
# With a real log it also prints what that log would teach the CubeXX curve.
HERE="$(cd "$(dirname "$0")" && pwd)"
T="$(mktemp -d)"
trap 'rm -rf "$T"' EXIT
cc -std=c11 -Wall -Wextra -Werror -o "$T/bl" "$HERE/battery-learn.c" && "$T/bl" "$@"
