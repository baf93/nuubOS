# title: Device trees: each panel gets the reset level and the supply its driver asks for
# level: nightly
# layer: I
# timeout: 60
# GitHub #50: the RG28XX took its panel node over from another model. Its
# ST7701 driver wants the reset pin active high and VCC/IOVCC, the NV3052C
# and panel-mipi ones active low and "power": music and a black screen.
I="$REPO/output/h700/images"; DTC="$REPO/output/h700/host/bin/dtc"
[ -x "$DTC" ] || qa_skip "no dtc in output/h700/host"
n=0
for f in "$I"/sun50i-h700-*.dtb; do
    p="$("$DTC" -I dtb -O dts "$f" 2>/dev/null | sed -n '/panel@0 {/,/port {/p')"
    [ -n "$p" ] || continue
    n=$((n + 1)); name="$(basename "$f" .dtb)"
    last="$(sed -n 's/.*reset-gpios = <.* \(0x[0-9a-f]*\)>;/\1/p' <<<"$p")"
    if grep -q 'rg28xx-panel' <<<"$p"; then
        check "$name: reset active high, VCC and IOVCC" bash -c '[ "$1" = 0x00 ] && grep -q "	VCC-supply" <<<"$2" && grep -q "IOVCC-supply" <<<"$2"' _ "$last" "$p"
    else
        check "$name: reset active low, power" bash -c '[ "$1" = 0x01 ] && grep -q "power-supply" <<<"$2"' _ "$last" "$p"
    fi
done
check "$n device trees with a panel" test "$n" -ge 15
qa_done
