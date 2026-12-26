#!/bin/sh
# What a console shows as its version (System Information, Software Update, web):
#   version-label.sh VERSION CODENAME
#   1.1.0                  -> 1.1.0 • "Beacon"
#   1.1.0-rc.1             -> 1.1.0-rc1 • "Beacon"
#   1.1.0-nightly.20261224 -> 1.1.0-20261224 • "Beacon"
# VERSION_ID, tags and file names keep the full form (docs/technical/releasing.md).
[ -n "${1:-}" ] && [ -n "${2:-}" ] || { echo "Usage: $0 VERSION CODENAME" >&2; exit 1; }
printf '%s • "%s"\n' "$(printf '%s' "$1" | sed -e 's/-nightly\./-/' -e 's/-rc\./-rc/')" "$2"
