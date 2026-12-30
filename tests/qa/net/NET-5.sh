# title: direct network: opened, closed, and left behind by a wifid that dies; the home Wi-Fi is back each time
# level: nightly
# layer: D
# timeout: 150
# User, 2026-12-29: netplay between two consoles without a router. One console
# is enough for its own side: what it opens, what it closes, what it leaves.
# The console is off the network meanwhile: it writes down what it sees.
# covers: dbus:Wifi:DirectHost dbus:Wifi:DirectLeave dbus:Wifi:GetDirect dbus:Wifi:GetDirectNetworks
qa_needs wifi
qa_require_idle
remote 'iw dev wlan0 link' | grep -q '^Connected' || qa_skip "Wi-Fi is not connected"
remote 'dbus-send --system --print-reply --dest=org.nuubOS.Wifi /org/nuubOS/Wifi org.nuubOS.Wifi1.GetDirect' | grep -q 'boolean true' ||
    { qa_bad "this console says it cannot open a direct network"; qa_done; }
check "a code that is not one is refused" bash -c "! remote 'dbus-send --system --print-reply --dest=org.nuubOS.Wifi /org/nuubOS/Wifi org.nuubOS.Wifi1.DirectJoin string:nuubOS-0042 string:12 2>/dev/null' | grep -q return"
remote 'cat > /tmp/qa-direct.sh' <<'EOS'
exec > /tmp/qa-direct.log 2>&1 < /dev/null
call() { dbus-send --system --print-reply --reply-timeout=20000 --dest=org.nuubOS.Wifi /org/nuubOS/Wifi "org.nuubOS.Wifi1.$1"; }
look() { # NAME: what there is now
    echo "$1 bar=$(sed -n s/^WIFI_STATE=//p /run/nuubos/statusd.state)"
    echo "$1 type=$(iw dev wlan0 info | sed -n 's/.*type //p')"
    echo "$1 key=$(wpa_cli -i wlan0 status | sed -n s/^key_mgmt=//p)"
    echo "$1 address=$(ip -4 -o addr show wlan0 | awk '{print $4}')"
    echo "$1 server=$(ps | grep -c '[u]dhcpd -f')"
    echo "$1 filter=$(grep -c '^iptable_filter ' /proc/modules)"
    echo "$1 ipv6off=$(cat /proc/sys/net/ipv6/conf/wlan0/disable_ipv6)"
    echo "$1 file=$(cat /run/nuubos/wifi-direct 2>/dev/null)"
}
home() { i=0; while [ $i -lt 40 ]; do iw dev wlan0 link | grep -q '^Connected' && ip -4 -o addr show wlan0 | grep -qv ' 10\.77\.' && break; sleep 0.5; i=$((i + 1)); done; echo "$1 back=$i"; sleep 1; }
up() { i=0; while [ $i -lt 24 ]; do [ "$(ps | grep -c '[u]dhcpd -f')" = 1 ] && break; sleep 0.5; i=$((i + 1)); done; sleep 1; }
sleep 1
call DirectHost; up; call GetDirect | sed 's/^/open /'; look open
call DirectLeave > /dev/null; home closed; look closed
call DirectHost > /dev/null; up
kill -9 "$(pidof nuubos-wifid)"; sleep 1; echo "killed server=$(ps | grep -c '[u]dhcpd -f')"
/etc/init.d/S44nuubos-wifid start > /dev/null; home again; look again
echo end
EOS
qa_restore 'rm -f /tmp/qa-direct.sh /tmp/qa-direct.log /tmp/qa-direct.guard*; [ ! -e /run/nuubos/wifi-direct ] || dbus-send --system --print-reply --dest=org.nuubOS.Wifi /org/nuubOS/Wifi org.nuubOS.Wifi1.DirectLeave >/dev/null'
# Nobody has to walk to a console that stays closed (2026-12-30): not reached
# in time, it restarts by itself.
guard=/tmp/qa-direct.guard.$$
remote "touch $guard; (sh -c 'sleep 170; [ ! -e $guard ] || reboot' &) >/dev/null 2>&1" < /dev/null
remote '(sh /tmp/qa-direct.sh &) >/dev/null 2>&1' < /dev/null
sleep 20
log=""
for _ in $(seq 1 20); do
    log="$(timeout 6 "${NUUBOS_QA_SSH:-ssh}" -o ConnectTimeout=3 -o ControlPath=none "$QA_TARGET" 'grep -q "^end\$" /tmp/qa-direct.log && rm -f /tmp/qa-direct.guard*; cat /tmp/qa-direct.log' 2>/dev/null)"
    grep -q '^end$' <<<"$log" && break; sleep 3
done
echo "$log" > "$QA_RUN/logs/direct.log"
grep -q '^end$' <<<"$log" || { qa_bad "the console did not come back (logs/direct.log): it restarts by itself"; qa_done; }
is() { check "$1" grep -qx "$2" <<<"$log"; }
is "open: an access point" "open type=AP"
is "open: WPA3" "open key=SAE"
is "open: its address" "open address=10.77.0.1/24"
is "open: one address service" "open server=1"
is "open: the packet filter is up" "open filter=1"
is "open: no IPv6 around it" "open ipv6off=1"
is "open: the top bar says so" "open bar=hotspot"
for t in closed again; do
    w="closed"; [ $t = again ] && w="after a wifid killed with it open"
    is "$w: connected at home" "$t type=managed"
    is "$w: the top bar too" "$t bar=connected"
    is "$w: no address service" "$t server=0"
    is "$w: no packet filter" "$t filter=0"
    is "$w: IPv6 as before" "$t ipv6off=0"
    is "$w: nothing noted" "$t file="
    check "$w: no direct address" bash -c "! grep -q '^$t address=10.77' <<<'$log'"
done
is "a killed wifid takes the address service with it" "killed server=0"
qa_log "$(grep back= <<<"$log" | tr '\n' ' ')(half seconds)"
qa_done
