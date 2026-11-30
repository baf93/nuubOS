# title: File Sharing (SMB): starts, share listed and readable with the credential
# level: rc
# layer: D
# timeout: 60
# changes: smb
command -v smbclient >/dev/null || qa_skip "smbclient not on the host"
st="$(remote 'nuubos-remotectl status')"
if [ "$(kv smb <<<"$st")" != 1 ]; then
    remote 'nuubos-remotectl set smb 1' >/dev/null
    qa_restore 'nuubos-remotectl set smb 0'
    qa_touched "File Sharing (SMB) turned on for the test, off again after"
fi
for _ in $(seq 1 20); do [ "$(remote 'nuubos-remotectl status' | kv running_smb)" = 1 ] && break; sleep 1; done
auth="$QA_RUN/.smbauth"; ( umask 077; printf 'username=root\npassword=%s\n' "$(qa_secret)" > "$auth" )
ls_out="$(smbclient -A "$auth" "//$(qa_host)/nuubOS" -c 'ls' 2>&1)"
rm -f "$auth"
check "share nuubOS lists /userdata (roms folder seen)" grep -q ' roms ' <<<"$ls_out"
qa_done
