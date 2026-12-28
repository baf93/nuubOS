# title: the Rust programs' own tests (Home, Quick Menu, admind)
# level: nightly
# layer: H
# timeout: 1500
# Built for the PC with the sources as they are, kept in .cache (a change: under a minute).
# The small compositor (csrc/) is C for ARM (NEON): an empty library in its place
# (build.rs NUUBOS_SCREEN_LIB); no test here calls it.
W="$REPO/.cache/nuubos/rust-tests"; I=nuubos-rust-tests:1; P="$REPO/package/nuubos"
docker image inspect $I >/dev/null 2>&1 || docker build -q -t $I "$REPO/tests/qa/host/rust" >/dev/null || { qa_bad "no test image"; qa_done; }
mkdir -p "$W/home" "$W/remote" "$W/target"
rsync -a --delete --exclude quick-menu --exclude vendor "$P/nuubui-home/src/" "$W/home/"
rsync -a --delete "$P/nuubos-quick-menu/src/" "$W/home/quick-menu/"
rsync -a --delete "$P/nuubos-remote/src/" "$W/remote/"
sed -i 's#path = "../nuubos-quick-menu"#path = "quick-menu"#' "$W/home/Cargo.toml"
for c in i-slint-core i-slint-renderer-software; do
    # The crate with our patches, unpacked again when one of them changed.
    k="$(cat "$REPO/patches/packages/$c/"*.patch | sha256sum)"
    [ "$(cat "$W/home/vendor/$c.key" 2>/dev/null)" = "$k" ] && continue
    d="$W/home/vendor/$c"; rm -rf "${d:?}"; mkdir -p "$d"
    tar -xzf "$REPO"/dl/br-cargo-home/registry/cache/*/$c-1.18.1.crate -C "$d" --strip-components=1
    for p in "$REPO/patches/packages/$c/"*.patch; do patch -s -p1 -d "$d" < "$p" || { qa_bad "$p"; qa_done; }; done
    echo "$k" > "$W/home/vendor/$c.key"
done
docker run --rm --user "$(id -u):$(id -g)" -v "$W:/w" $I sh -c 'echo > /tmp/e.c; cc -shared -o /w/target/libnuubos_screen.so /tmp/e.c' || { qa_bad "no stand-in library"; qa_done; }
run() { # NAME FOLDER [cargo arguments]
    local n="$1" d="$2" log="$QA_RUN/logs/rust-$1.log"; shift 2
    docker run --rm --user "$(id -u):$(id -g)" --network none -e HOME=/tmp -e CARGO_HOME=/workspace/dl/br-cargo-home \
        -e CARGO_TARGET_DIR=/w/target/$n -e CARGO_PROFILE_TEST_DEBUG=0 -e CARGO_PROFILE_DEV_DEBUG=0 -e NUUBOS_SCREEN_LIB=/w/target -e LD_LIBRARY_PATH=/w/target \
        -e RUSTFLAGS="-Clink-arg=-Wl,--unresolved-symbols=ignore-all" -e PATH=/usr/bin:/bin:/workspace/output/h700/host/bin \
        -e PKG_CONFIG=/usr/bin/pkg-config -v "$REPO:/workspace:ro" -v "$REPO/dl/br-cargo-home:/workspace/dl/br-cargo-home" \
        -v "$W:/w" -w "/w/$d" $I cargo test --offline "$@" > "$log" 2>&1
    local rc=$? t; t="$(sed -n 's/^test result: ok\. \([0-9]*\) passed.*/\1/p' "$log" | awk '{ n += $1 } END { print n + 0 }')"
    [ $rc = 0 ] || grep -E "^error|panicked|FAILED|failed" -A4 "$log" | head -20
    echo "$rc $t" > "$QA_RUN/rust-$n"
}
run home home --bins & run menu home/quick-menu --bins --lib & run admind remote & wait
for n in home menu admind; do
    read -r rc t < "$QA_RUN/rust-$n"
    check "$n: $t tests pass" test "$rc" = 0 -a "$t" -gt 0
done
qa_done
