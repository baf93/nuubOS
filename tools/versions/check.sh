#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-3.0-or-later
# Pinned versions against upstream (tools/versions/check.py). Buildroot's
# show-info runs through compile.sh in the development container (it only
# reads the configuration: nothing is built); never while a build is running.
#   tools/versions/check.sh [OUT.md]
set -u
cd "$(dirname "$0")/../.."
# A running build = a running development container (pgrep -f would also
# match the shell that started this script).
if docker ps --filter ancestor=nuubos-dev:0.5 -q | grep -q .; then echo "a build is running: try later" >&2; exit 1; fi
mkdir -p output/versions
docker run --rm --user "$(id -u):$(id -g)" -e HOME=/workspace/.docker-home \
    -e BR2_DL_DIR=/workspace/dl -v "$PWD:/workspace" -w /workspace nuubos-dev:0.5 \
    ./scripts/compile.sh -s show-info > output/versions/show-info.raw || exit 1
# compile.sh prints its own banner first: the JSON is the line starting with {.
grep '^{' output/versions/show-info.raw > output/versions/show-info.json || exit 1
python3 -I tools/versions/check.py output/versions/show-info.json --md "${1:-output/versions/versions.md}"
