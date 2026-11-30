# title: Kernel log since boot: no oops, warnings, GPU/IOMMU faults or I/O errors
# level: nightly
# layer: D
# timeout: 30
remote 'dmesg' > "$QA_RUN/dmesg-boot.txt"
pat='Oops|BUG:|WARNING:|Call trace|Kernel panic|panfrost.*(fault|timeout|reset)|sun50i-iommu.*Page fault|rtw88.*(failed|error|timeout)|mmc[0-9]+:.*(error|timeout)|EXT4-fs error|I/O error|Unable to handle|hung_task|soft lockup|segfault'
allow="${QA_DMESG_ALLOW:-^$}"
bad="$(grep -E "$pat" "$QA_RUN/dmesg-boot.txt" | grep -v -E "$allow" | head -20)"
if [ -n "$bad" ]; then
    qa_bad "kernel log has errors:"; while IFS= read -r l; do qa_log "$l"; done <<<"$bad"
else
    qa_ok "kernel log clean ($(wc -l < "$QA_RUN/dmesg-boot.txt") lines)"
fi
qa_done
