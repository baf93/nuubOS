# title: Wi-Fi associated, IPv4 address, DNS answers
# level: nightly
# layer: D
# timeout: 40
qa_needs wifi
link="$(remote 'iw dev wlan0 link')"
check "associated ($(grep -o 'SSID: .*' <<<"$link" | head -1 | sed 's/SSID: .*/SSID set/'))" grep -q '^Connected' <<<"$link"
qa_log "$(grep -E 'signal|tx bitrate' <<<"$link" | tr -s ' \t' ' ' | tr '\n' ';')"
ip4="$(remote "ip -4 -o addr show wlan0 | awk '{print \$4}'")"
check "IPv4 address ($ip4)" test -n "$ip4"
check "default route" bash -c "remote 'ip route' | grep -q '^default'"
for h in downloads.sourceforge.net github.com; do
    check "DNS resolves $h" bash -c "remote 'ping -c1 -W2 $h 2>&1' | grep -q '^PING $h ('"
done
qa_done
