# title: The version a console shows: number, date of a nightly, codename, never the commit; the installed image's, not a program's
# level: nightly
# layer: H
# timeout: 30
cd "$REPO"
l() { scripts/version-label.sh "$1" Beacon; }
check "stable" test "$(l 1.1.0)" = '1.1.0 • "Beacon"'
check "RC" test "$(l 1.1.0-rc.1)" = '1.1.0-rc1 • "Beacon"'
check "nightly" test "$(l 1.1.0-nightly.20261224)" = '1.1.0-20261224 • "Beacon"'
check "CODENAME is one word" grep -qE '^[A-Z][a-z]+$' CODENAME
# System Information said "1.1.0 • unknown" on a nightly: compiled into
# nuubos-systemd, which is not built again for every image (2026-12-26).
check "nuubos-systemd reads the image's label" bash -c '! grep -q "describe\|/VERSION" package/nuubos/nuubos-system/nuubos-system.mk && grep -q /usr/share/nuubos/version-label package/nuubos/nuubos-system/src/systemd.c'
check "Home and the web show no commit" bash -c '! grep -q "nuubos.build" package/nuubos/nuubui-home/src/src/*.rs package/nuubos/nuubos-remote/src/web/www/pages.js'
qa_done
