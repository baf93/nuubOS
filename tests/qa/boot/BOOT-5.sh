# title: STATE was checked before it was mounted at this boot (S03nuubos-state, e2fsck) and is clean
# level: nightly
# layer: D
# timeout: 30
out="$(remote 'cat /run/nuubos/state-fsck 2>/dev/null || echo missing; dmesg | grep -c "mmcblk0p3): warning: mounting fs with errors"')"
rc="$(sed -n 's/^rc=//p' <<<"$out")"
withErrors="$(tail -n 1 <<<"$out")"
if grep -qx missing <<<"$out"; then
    qa_bad "no /run/nuubos/state-fsck: STATE was not checked at boot (e2fsck missing?)"
elif [ "$rc" != 0 ] && [ "$rc" != 1 ]; then
    qa_bad "STATE check rc=$rc:"; while IFS= read -r l; do qa_log "$l"; done <<<"$out"
elif [ "$withErrors" != 0 ]; then
    qa_bad "STATE mounted with errors after the check"
else
    qa_ok "STATE checked at boot (rc=$rc), mounted clean"
fi
qa_done
