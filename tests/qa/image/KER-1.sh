# title: Kernel config: debug options off, required drivers on
# level: nightly
# layer: I
# timeout: 30
cfg="$(ls -d "$REPO"/output/h700/build/linux-[0-9]*/ 2>/dev/null | grep -v -- -rc | sort -V | tail -n1).config"
[ -f "$cfg" ] || qa_skip "no kernel .config in output/"
qa_log "$cfg"
while IFS= read -r l; do
    case "$l" in ''|'# Kernel'*) continue ;; esac
    check "$l" grep -qxF -- "$l" "$cfg"
done < "$QA_ROOT/expect/kernel.conf"
qa_done
