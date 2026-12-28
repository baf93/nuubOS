# title: Storage: SD1 and SD2 healthy and writable (QA file, removed)
# level: rc
# layer: D
# timeout: 60
st="$(remote 'nuubos-storagectl status')"
check "storage ready, health OK" test "$(kv STORAGE_READY <<<"$st")" = 1 -a "$(kv STORAGE_HEALTH <<<"$st")" = OK
check "no action required (got $(kv ACTION_REQUIRED <<<"$st"))" test "$(kv ACTION_REQUIRED <<<"$st")" = NONE
check "STATE has room for the settings (20 MB free)" test "$(remote "df -Pk /state" | awk 'END { print $4 }')" -ge 20480
rw() {  # rw DIR: write, sync, read back, delete 4 MiB in DIR/.nuubos-qa
    remote "d='$1/.nuubos-qa'; mkdir -p \"\$d\" && dd if=/dev/urandom of=\"\$d/t\" bs=1M count=4 2>/dev/null && sync && a=\$(md5sum < \"\$d/t\") && echo 3 > /proc/sys/vm/drop_caches && b=\$(md5sum < \"\$d/t\"); rm -rf \"\$d\"; [ \"\$a\" = \"\$b\" ]"
}
check "SD1 /userdata write + read back" rw /userdata
if [ "$(kv SD2_STATE <<<"$st")" = ready ]; then
    qa_log "SD2 $(kv SD2_FS <<<"$st") $(remote 'df -h /media/sd2 | tail -1' | awk '{print $4" free"}')"
    check "SD2 write + read back" rw /media/sd2
else
    qa_log "SD2 state $(kv SD2_STATE <<<"$st"): not tested"
fi
qa_done
