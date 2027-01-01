# title: Syncthing on folders of choice: a folder is added, shared by Syncthing itself, an overlapping one refused, removed with its files left (QA profile, no other device)
# level: nightly
# layer: D
# needs: qa-profile qa-sock
# timeout: 120
# covers: daemon:syncd:GAME daemon:syncd:EXTRA_ADD daemon:syncd:EXTRA_REMOVE
qa_needs qa-sock
qa_require_idle
qa_in_qa_profile || { qa_bad "not in the QA profile"; qa_done; }
s() { qsock syncd "$1" 20; }
st="$(s STATUS)"
grep -q '^extra=screenshots/QA Sync' <<<"$st" && { qa_bad "left from an earlier run"; qa_done; }
was="$(kv enabled <<<"$st")"
user="$(qa_profile_id)"
qa_restore "/tmp/qa-sock syncd 'EXTRA_REMOVE\tscreenshots/QA Sync' 20; [ '$was' = 1 ] || /tmp/qa-sock syncd DISABLE 20; true"
qa_touched "Syncthing in the QA profile: on for the test, back to $was after"
[ "$was" = 1 ] || check "ENABLE" test "$(s ENABLE)" = OK
for _ in $(seq 1 40); do [ "$(s STATUS | kv running)" = 1 ] && break; sleep 1; done
check "Syncthing runs" test "$(s STATUS | kv running)" = 1
real="$(s STATUS | sed -n 's/^place=screenshots\t//p' | head -n1)"
[ -n "$real" ] || { qa_bad "no screenshots place in the snapshot"; qa_done; }
qa_restore "rm -rf '$real/QA Sync'"
remote "mkdir -p '$real/QA Sync' && echo qa > '$real/QA Sync/file'"
check "EXTRA_ADD" test "$(s 'EXTRA_ADD\tscreenshots/QA Sync')" = OK
for _ in $(seq 1 20); do s STATUS | grep -q '^extra=screenshots/QA Sync' && break; sleep 0.5; done
line="$(s STATUS | sed -n 's/^extra=screenshots\/QA Sync\t//p')"
check "listed with its id ($line)" test -n "$line"
# A Syncthing that has just started takes it when it is ready.
in_config() { local i; for i in $(seq 1 30); do remote "grep -qs 'path=\"[^\"]*QA Sync\"' /userdata/users/$user/appdata/syncthing/config.xml" && return 0; sleep 1; done; return 1; }
check "in Syncthing's own configuration" in_config
check "state known ($(s STATUS | sed -n 's/^extra=screenshots\/QA Sync\t[^\t]*\t//p'))" bash -c "qsock syncd STATUS | grep -qE \$'^extra=screenshots/QA Sync\t[^\t]+\t(idle|scanning|syncing)'"
check "a folder inside it is refused (overlap)" bash -c "s_out=\"\$(qsock syncd 'EXTRA_ADD\tscreenshots/QA Sync/file' 20)\"; [[ \"\$s_out\" == ERR* ]]"
check "a place outside the user's folders is refused" bash -c "[[ \"\$(qsock syncd 'EXTRA_ADD\t../../etc' 20)\" == ERR* ]]"
# A game's files with no other device: nothing to say (sync.py has the rest).
check "GAME without a device: off" bash -c "[[ \"\$(qsock syncd 'GAME\t$real/QA Sync/file' 20)\" == 'OK off'* ]]"
check "EXTRA_REMOVE" test "$(s 'EXTRA_REMOVE\tscreenshots/QA Sync')" = OK
check "gone from the list" bash -c "! qsock syncd STATUS | grep -q '^extra=screenshots/QA Sync'"
check "its files stay" remote "[ -s '$real/QA Sync/file' ]"
qa_done
