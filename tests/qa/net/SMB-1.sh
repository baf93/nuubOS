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
check "share list complete" grep -q '^end=1' <<<"$browse"
command -v smbclient >/dev/null || { qa_log "smbclient not on the host: share contents not read"; qa_done; }
auth="$QA_RUN/.smbauth"; ( umask 077; printf 'username=root\npassword=%s\n' "$(qa_secret)" > "$auth" )
ls_out="$(smbclient -A "$auth" "//$(qa_host)/nuubOS" -c 'ls' 2>&1)"
rm -f "$auth"
check "share nuubOS lists /userdata (roms folder seen)" grep -q ' roms ' <<<"$ls_out"
qa_done
