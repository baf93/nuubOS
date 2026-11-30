# title: Wi-Fi SDIO bus came up in the qualified mode (RC5 regression)
# level: nightly
# layer: D
# timeout: 20
line="$(remote 'dmesg' | grep -E 'mmc1: new .*SDIO card' | tail -n1)"
qa_log "${line:-no SDIO card line}"
check "mmc1 SDIO card found" test -n "$line"
check "mode is '${QA_SDIO_MODE:-high speed}'" grep -q "new ${QA_SDIO_MODE:-high speed} SDIO card" <<<"$line"
qa_done
