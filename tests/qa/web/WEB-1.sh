# title: Web Administration: starts, HTTP redirect, TLS certificate, sign-in
# level: nightly
# layer: D
# timeout: 90
# changes: web
check "Web Administration running" web_on
h="$(qa_host)"
r="$(curl -s --max-time 10 -o /dev/null -w '%{http_code} %{redirect_url}' "http://$h/")"
check "http:// answers 308 to https (got: $r)" grep -qE "^308 https://" <<<"$r"
code="$(curl -sk --max-time 10 -o /dev/null -w '%{http_code}' "https://$h/")"
check "https:// page answers 200 (got $code)" test "$code" = 200
fp_dev="$(remote 'nuubos-remotectl status' | kv web_fingerprint | tr -d ':' | tr 'A-F' 'a-f')"
fp_srv="$(echo | timeout 10 openssl s_client -connect "$h:443" 2>/dev/null | openssl x509 -noout -fingerprint -sha256 2>/dev/null | sed 's/.*=//' | tr -d ':' | tr 'A-F' 'a-f')"
check "served certificate = the console's fingerprint" test -n "$fp_srv" -a "$fp_srv" = "$fp_dev"
end="$(echo | timeout 10 openssl s_client -connect "$h:443" 2>/dev/null | openssl x509 -noout -checkend 2592000 2>/dev/null)"
check "certificate valid for 30+ days" grep -q 'will not expire' <<<"$end"
# One wrong password (the lockout starts at 4), then the right one.
code="$(web_curl /api/login -o /dev/null -w '%{http_code}' -H 'Content-Type: application/json' -H 'X-NuubOS: 1' -H "Origin: https://$h" --data-binary '{"user":"root","password":"qa-wrong-password"}')"
check "wrong password refused (got $code)" test "$code" = 401 -o "$code" = 403
check "sign-in with the device credential" web_login
code="$(web_curl /api/session -o /dev/null -w '%{http_code}')"
check "session valid after sign-in (got $code)" test "$code" = 200
qa_done
