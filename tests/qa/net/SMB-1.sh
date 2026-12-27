# title: File Sharing (SMB): starts, share listed and readable with the credential; the console lists its own shares (libsmb2)
# level: rc
# layer: D
# timeout: 60
# changes: smb
st="$(remote 'nuubos-remotectl status')"
if [ "$(kv smb <<<"$st")" != 1 ]; then
    remote 'nuubos-remotectl set smb 1' >/dev/null
    qa_restore 'nuubos-remotectl set smb 0'
    qa_touched "File Sharing (SMB) turned on for the test, off again after"
fi
for _ in $(seq 1 20); do [ "$(remote 'nuubos-remotectl status' | kv running_smb)" = 1 ] && break; sleep 1; done
# Add Network Location's share list (nuubos-smb-browse, libsmb2 share enum,
# 7.0 API since Beacon) against the console's own server.
browse="$(remote "printf '%s\n' '$(qa_secret)' | /usr/libexec/nuubos-smb-browse shares 127.0.0.1 root" 2>&1)"
check "the console lists its own share nuubOS (libsmb2)" grep -q '^share=nuubOS' <<<"$browse"
# A second card is a share of its own (Discord 2026-12-23).
if remote "grep -q ' /media/sd2 ' /proc/mounts"; then
    check "the second card is listed as SD2" grep -q '^share=SD2' <<<"$browse"
else
    check "no SD2 share without a second card" bash -c "! grep -q '^share=SD2'" <<<"$browse"
fi
check "share list complete" grep -q '^end=1' <<<"$browse"
command -v smbclient >/dev/null || { qa_log "smbclient not on the host: share contents not read"; qa_done; }
auth="$QA_RUN/.smbauth"; ( umask 077; printf 'username=root\npassword=%s\n' "$(qa_secret)" > "$auth" )
ls_out="$(smbclient -A "$auth" "//$(qa_host)/nuubOS" -c 'ls' 2>&1)"
sd2_out="$(remote "grep -q ' /media/sd2 ' /proc/mounts" && smbclient -A "$auth" "//$(qa_host)/SD2" -c 'ls' 2>&1)"
rm -f "$auth"
check "share nuubOS lists /userdata (roms folder seen)" grep -q ' roms ' <<<"$ls_out"
[ -z "$sd2_out" ] || check "share SD2 lists the card (roms folder seen)" grep -q ' roms ' <<<"$sd2_out"
qa_done
