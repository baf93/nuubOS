# title: 32-bit ports: with the runtime in the image (nightly 2) a 32-bit-only port runs without a download and install/remove are refused; else a 32-bit-only port is refused without the runtime (ERR armhf), the runtime downloads (SourceForge, SHA-256), the port then runs with SDL2 (+ mixer/image/ttf), EGL/GLES, OpenAL, FreeType from it, the runtime is unmounted after and removed, an older runtime version goes at install
# level: rc
# layer: D
# timeout: 1800
# covers: daemon:portsd:RT_INSTALL daemon:portsd:RT_REMOVE
# docs/dev/ports-armhf.md (1.1 "Beacon", PR #57). The test program is
# tests/qa/device/qa-armhf.c (tests/qa/device/build.sh).
qa_require_idle
bin="$REPO/.cache/nuubos/qa-armhf"
[ -x "$bin" ] || qa_skip "no qa-armhf (run tests/qa/device/build.sh)"
root="$(remote 'nuubos-libraryctl status' | kv ports_root)"; root="${root:-/userdata/roms/ports}"
rt="$root/.nuubos/$(sed -n 's/^NUUBOS_PORTS_ARMHF_FILE = //p' "$REPO/package/nuubos/nuubos-ports/nuubos-ports.mk")"
qa_log "ports folder $root, runtime $rt"
w() { for _ in $(seq 1 "$3"); do [ "$(remote 'nuubos-portsctl status' | kv "$1")" = "$2" ] && return 0; sleep 1; done; return 1; }
had_home=0; remote "[ -e '$root/.nuubos' ]" && had_home=1
# PortMaster is needed to launch ports: installed for the test when absent.
if [ "$(remote 'nuubos-portsctl status' | kv portmaster)" != installed ]; then
    qa_restore "nuubos-portsctl status | grep -q '^portmaster=installed' && { nuubos-portsctl portmaster remove; sleep 5; nuubos-libraryctl scan; }; [ $had_home = 1 ] || rm -rf '$root/.nuubos'; true"
    qa_touched "PortMaster installed for the test, removed after"
    check "PortMaster install starts" bash -c "remote 'nuubos-portsctl portmaster install' | grep -q '^OK'"
    check "PortMaster installed (real download)" w portmaster installed 300
fi
builtin="$(remote 'nuubos-portsctl status' | kv armhf_builtin)"
qa_log "runtime in the image: ${builtin:-0}"
# A runtime the user already has is put aside and comes back after.
# Outside .nuubos: the install deletes every other nuubos-armhf-runtime-* there.
keep="$root/.qa-keep-armhf-runtime"
if remote "[ -e '$rt' ]"; then
    remote "mv '$rt' '$keep'"
    qa_restore "rm -f '$rt'; [ -e '$keep' ] && mv '$keep' '$rt'; true"
    qa_touched "the user's 32-bit runtime set aside during the test, put back after"
else
    qa_restore "rm -f '$rt' '$rt.part'; true"
fi
# A scan in between would list the port: its entry goes with the official delete.
cleanup="rm -rf '$root/QA Port 32.sh' '$root/qa-armhf'; for id in \$(grep -F 'QA Port 32.sh' /userdata/library/catalog.tsv | cut -f1); do nuubos-libraryctl delete \$id confirm; done"
qa_restore "$cleanup"
qa_touched "test port 'QA Port 32.sh' in $root, removed after"
remote "mkdir -p '$root/qa-armhf' && cat > '$root/qa-armhf/qa-armhf' && chmod +x '$root/qa-armhf/qa-armhf'" < "$bin"
remote "cat > '$root/QA Port 32.sh' && chmod +x '$root/QA Port 32.sh'" <<'PORT'
#!/bin/bash
# nuubOS QA test port: a 32-bit ARM program only (PortMaster GAMEDIR).
GAMEDIR="/$directory/ports/qa-armhf"
d=/roms/ports/qa-armhf
{ /roms/ports/qa-armhf/qa-armhf
  grep -q ' /usr/lib/arm-linux-gnueabihf ' /proc/mounts && echo "runtime=mounted" || echo "runtime=missing"
} > "$d/result" 2>&1
sleep 120
PORT
if [ "$builtin" = 1 ]; then
    # The image's runtime: nothing to download, nothing to remove.
    check "runtime in the image: installed" bash -c "remote 'nuubos-portsctl status' | grep -qx 'armhf=installed'"
    check "runtime in the image: install refused" bash -c "remote 'nuubos-portsctl armhf install' | grep -q '^ERR builtin'"
    check "runtime in the image: remove refused" bash -c "remote 'nuubos-portsctl armhf remove' | grep -q '^ERR builtin'"
else
out="$(remote "nuubos-portsctl launch 'QA Port 32.sh'")"
check "without the runtime: refused with ERR armhf ($out)" grep -q '^ERR armhf' <<<"$out"
# An older runtime version left on the card goes when the new one is in.
old="$root/.nuubos/nuubos-armhf-runtime-0.squashfs"
remote "mkdir -p '$root/.nuubos' && echo qa > '$old'"
qa_restore "rm -f '$old'"
qa_touched "fake old runtime $old, removed by the install (older real versions are removed too, as on any console)"
check "runtime download starts" bash -c "remote 'nuubos-portsctl armhf install' | grep -q '^OK'"
check "runtime downloaded and verified (real download)" w armhf installed 1500
check "older runtime version removed by the install" bash -c "remote \"[ ! -e '$old' ]\""
st="$(remote 'nuubos-portsctl status')"
check "no download error ($(kv armhf_error <<<"$st"))" test -z "$(kv armhf_error <<<"$st")"
check "the downloaded file has the size the image announces" bash -c \
    "[ \"\$(remote \"wc -c < '$rt'\" | tr -d ' ')\" = '$(kv armhf_size <<<"$st")' ]"
fi
out="$(remote "nuubos-portsctl launch 'QA Port 32.sh'")"
check "with the runtime: launch ($out)" grep -q '^OK' <<<"$out"
check "session running" w state running 15
for _ in $(seq 1 20); do remote "grep -q '^result=' '$root/qa-armhf/result' 2>/dev/null" && break; sleep 1; done
res="$(remote "cat '$root/qa-armhf/result' 2>/dev/null")"
qa_log "$(tr '\n' ' ' <<<"$res")"
check "the 32-bit program ran" grep -q '^armhf=32-bit' <<<"$res"
check "SDL2 + add-ons, EGL, GLESv2, libstdc++, OpenAL, FreeType, bzip2 load from the runtime" grep -q '^result=pass' <<<"$res"
check "runtime mounted in the session" grep -q '^runtime=mounted' <<<"$res"
remote 'nuubos-portsctl quit' >/dev/null; check "quit, back to idle" w state idle 15
check "runtime unmounted after the session" bash -c "! remote 'grep -q ports-armhf /proc/mounts'"
if [ "$builtin" != 1 ]; then
check "runtime removal" bash -c "remote 'nuubos-portsctl armhf remove' | grep -q '^OK'"
check "runtime removed" w armhf absent 30
check "no runtime file left" bash -c "remote \"[ ! -e '$rt' ] && [ ! -e '$rt.part' ]\""
fi
remote "$cleanup" >/dev/null
qa_done
