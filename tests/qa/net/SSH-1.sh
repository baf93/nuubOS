# title: SSH and SFTP with the device credential; SFTP starts in /userdata
# level: nightly
# layer: D
# timeout: 40
check "SSH runs a command" bash -c "remote true"
mapfile -t o < <(qa_ssh_opts)
pwd_out="$(echo pwd | sftp -q -b - -S "${NUUBOS_QA_SSH:-ssh}" "${o[@]}" "$QA_TARGET" 2>&1)"
check "SFTP session starts in /userdata" grep -q 'Remote working directory: /userdata' <<<"$pwd_out"
qa_done
