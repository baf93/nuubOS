#!/bin/sh
# Host test: nuubos-remotectl credential/policy. The Web administration
# daemon has its own unit tests: cargo test in package/nuubos/nuubos-remote/src.
# Run: sh package/nuubos/nuubos-remote/tests/remote.sh
HERE="$(cd "$(dirname "$0")" && pwd)"
CTL="$HERE/../src/nuubos-remotectl"
T="$(mktemp -d)"
trap 'rm -rf "${T:?}"' EXIT
FAIL=0
ck() { if eval "$2"; then :; else echo "[FAIL] $1"; FAIL=1; fi; }

# Fake tools: libraryctl, biosctl.
mkdir -p "$T/bin"
cat > "$T/bin/libraryctl" <<'EOC'
#!/bin/sh
echo "$*" >> "$LOG"
case "$1" in
  status) printf 'user=u\nscanning=0\ngames=2\nsystem=snes\tSuper Nintendo\t2\t1400\t#000\t\nend=1\n' ;;
  games) printf 'game=0123456789abcdef\tsnes\tMario "World"\t\t1400\t0\t0\t1\t0\nend=1\n' ;;
  delete) [ "$2" = 0123456789abcdef ] && [ "$3" = confirm ] && echo OK ;;
  scan) echo OK ;;
esac
EOC
printf '#!/bin/sh\nprintf "system=psx\\tPlayStation\\tpcsx\\tmissing\\t0\\t1\\nfile=psx\\tscph5501.bin\\t1\\tmissing\\tUS BIOS\\nend=1\\n"\n' > "$T/bin/biosctl"
# Fake busybox mkpasswd: deterministic "hash" of the password on fd 0.
printf '#!/bin/sh\nprintf "\\$6\\$t\\$%%s\\n" "$(md5sum | cut -c1-16)"\n' > "$T/bin/mkpasswd"
chmod +x "$T/bin/"*
export PATH="$T/bin:$PATH" LOG="$T/calls"

R="$T/root"
mkdir -p "$R/etc" "$R/state/ssh/root"
printf 'root::::::::\ndaemon:*:::::::\n' > "$R/etc/shadow"
ctl() { NUUBOS_ROOT="$R" NUUBOS_REMOTE_NO_DAEMONS=1 sh "$CTL" "$@"; }

ctl start
PW="$(ctl credential show)"
ck "credential generated, formatted" 'echo "$PW" | grep -Eq "^[a-z2-9]{4}-[a-z2-9]{4}-[a-z2-9]{4}$"'
ck "credential root-only" '[ "$(stat -c %a "$R/state/remote/credential")" = 600 ]'
hash_of() { printf '%s' "$1" | mkpasswd -m sha512 -P 0; }
ck "root password = credential" '[ "$(head -n1 "$R/etc/shadow")" = "root:$(hash_of "$PW"):::::::" ] && [ "$(sed -n 2p "$R/etc/shadow")" = "daemon:*:::::::" ]'
ck "shadow root-only" '[ "$(stat -c %a "$R/etc/shadow")" = 600 ]'
printf 'root::::::::\ndaemon:*:::::::\n' > "$R/etc/shadow"
ck "start re-applies shadow after an image update" 'ctl start; [ "$(head -n1 "$R/etc/shadow")" = "root:$(hash_of "$PW"):::::::" ]'
ck "no web digest file any more" '[ ! -e "$R/state/remote/web.htdigest" ]'
ck "services disabled by default" 'ctl status | grep -q "^ssh=0" && ctl status | grep -q "^web=0" && ctl status | grep -q "^smb=0"'
ck "restart keeps the credential" 'ctl start; [ "$(ctl credential show)" = "$PW" ]'
ck "enable web" '[ "$(ctl set web 1)" = OK ] && ctl status | grep -q "^web=1"'
ck "bad service rejected" '! ctl set telnet 1 >/dev/null'
ck "USB MTP and ADB off by default" 'ctl status | grep -q "^mtp=0" && ctl status | grep -q "^adb=0"'
ck "enable MTP" '[ "$(ctl set mtp 1)" = OK ] && ctl status | grep -q "^mtp=1" && ctl status | grep -q "^adb=0"'
ck "enable ADB" '[ "$(ctl set adb 1)" = OK ] && ctl status | grep -q "^adb=1"'
ck "bad USB value rejected" '! ctl set adb 2 >/dev/null'
ck "USB connection reported" 'ctl status | grep -q "^usb_connected=0"'
ck "MTP shares the user storage over FunctionFS" 'c="$(ctl mtp-conf)"; echo "$c" | grep -qx "storage \"/userdata\" \"nuubOS\" \"rw\"" && echo "$c" | grep -qx "usb_functionfs_mode 0x1" && echo "$c" | grep -qx "sync_when_close 0x1" && [ -s "$R/run/nuubos/umtprd.conf" ]'
# The second card in SMB and MTP: there while mounted, gone before an eject.
export NUUBOS_MOUNTS="$T/mounts" NUUBOS_KSMBD_CONF="$HERE/../src/ksmbd.conf"
echo '/dev/mmcblk0p6 /userdata exfat rw 0 0' > "$T/mounts"
SC="$R/run/nuubos/ksmbd.conf"; MC="$R/run/nuubos/umtprd.conf"
ctl set smb 1 >/dev/null
ck "SMB: only the user storage without a second card" 'ctl smb-conf | grep -c "^\[" | grep -qx 2 && grep -q "path = /userdata" "$SC"'
echo '/dev/mmcblk2p1 /media/sd2 exfat rw 0 0' >> "$T/mounts"
ctl card >/dev/null
ck "SMB: SD2 when the card comes, same login" '[ "$(sed -n "/^\[SD2\]/,\$p" "$SC" | grep -c "path = /media/sd2\|valid users = root\|guest ok = no")" = 3 ]'
ck "MTP: SD2 when the card comes after the start" 'grep -q "^storage \"/media/sd2\"" "$MC"'
ctl card release >/dev/null
ck "both let go of the card before it is ejected" '! grep -q "sd2" "$SC" && ! grep -q "sd2" "$MC" && grep -q "/userdata" "$SC"'
ctl card >/dev/null
ck "the card is back when it was not ejected" 'grep -q "^\[SD2\]" "$SC" && grep -q sd2 "$MC"'
ctl set smb 0 >/dev/null
ck "MTP and ADB off again" '[ "$(ctl set mtp 0)" = OK ] && [ "$(ctl set adb 0)" = OK ] && ctl status | grep -q "^mtp=0"'
ctl credential regenerate >/dev/null
PW2="$(ctl credential show)"
ck "regenerate changes it" '[ "$PW2" != "$PW" ]'
ck "regenerate updates root password" '[ "$(head -n1 "$R/etc/shadow")" = "root:$(hash_of "$PW2"):::::::" ]'

# An authorized_keys file does not turn SSH on.
R2="$T/root2"; mkdir -p "$R2/etc" "$R2/state/ssh/root"
printf 'root::::::::\n' > "$R2/etc/shadow"; echo "ssh-ed25519 AAAA dev" > "$R2/state/ssh/root/authorized_keys"
NUUBOS_ROOT="$R2" NUUBOS_REMOTE_NO_DAEMONS=1 sh "$CTL" start
ck "SSH off by default even with keys" 'NUUBOS_ROOT="$R2" NUUBOS_REMOTE_NO_DAEMONS=1 sh "$CTL" status | grep -q "^ssh=0"'
ck "two devices, two credentials" '[ "$(NUUBOS_ROOT="$R2" NUUBOS_REMOTE_NO_DAEMONS=1 sh "$CTL" credential show)" != "$PW2" ]'

# Public keys (EPIC-039): checked, fingerprinted like ssh-keygen, root-only.
ssh-keygen -q -t ed25519 -N '' -C 'laptop key' -f "$T/k1" && ssh-keygen -q -t rsa -b 2048 -N '' -f "$T/k2" -C ''
fp_of() { ssh-keygen -lf "$1" | cut -d' ' -f2; }
ck "add ed25519 key" '[ "$(ctl keys add < "$T/k1.pub")" = "OK $(fp_of "$T/k1.pub")" ]'
ck "add rsa key" 'ctl keys add < "$T/k2.pub" | grep -q "^OK SHA256:"'
ck "comment control characters dropped" '[ "$(ctl keys list | grep -c "laptop key$")" = 1 ]'
ck "list: fingerprint, type, comment" 'ctl keys list | grep -q "^key=$(fp_of "$T/k1.pub")	ssh-ed25519	laptop key$"'
ck "same key twice refused" '[ "$(ctl keys add < "$T/k1.pub")" = "ERR exists" ]'
ck "not a key refused" '[ "$(echo "ssh-ed25519 notakey" | ctl keys add)" = "ERR key" ]'
ck "options refused" '[ "$(printf "command=\"sh\" %s\n" "$(cat "$T/k1.pub")" | ctl keys add)" = "ERR type" ]'
ck "type must match the blob" '[ "$(cut -d" " -f2 "$T/k1.pub" | sed "s/^/ssh-rsa /" | ctl keys add)" = "ERR key" ]'
ck "authorized_keys root-only" '[ "$(stat -c %a "$R/state/ssh/root/authorized_keys")" = 600 ] && [ "$(wc -l < "$R/state/ssh/root/authorized_keys")" = 2 ]'
ck "remove a key" '[ "$(ctl keys remove "$(fp_of "$T/k1.pub")")" = OK ] && ! ctl keys list | grep -q ssh-ed25519 && ctl keys list | grep -q ssh-rsa'
ck "remove unknown key" '[ "$(ctl keys remove SHA256:nope)" = "ERR missing" ]'
ck "credential still works with keys" '[ "$(head -n1 "$R/etc/shadow")" = "root:$(hash_of "$PW2"):::::::" ]'

[ "$FAIL" = 0 ] && echo "[PASS] remote"
exit "$FAIL"
