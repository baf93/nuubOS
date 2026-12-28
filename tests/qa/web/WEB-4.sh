# title: Theme Studio on the console: a theme with a picture saved, a version brought back, exported, deleted, imported again
# level: nightly
# layer: D
# timeout: 120
# changes: web,themes
# covers: web.op:theme.edit web.op:theme.duplicate web.op:theme.export web.op:theme.import web.op:theme.version_save web.op:theme.version_restore web.op:theme.version_remove web.topic:theme_source
# Until 2026-12-28 the export was the bare theme.json and there was no way
# back in from the page: a theme with pictures could not be shared.
w="$QA_RUN/web-4"; mkdir -p "$w"
user="$(remote 'nuubos-usersctl status' | kv active)"
was="$(remote "nuubos-themectl selected '$user'" | kv id)"
check "Web Administration running" web_on
check "sign-in" web_login || qa_done
j() { python3 -I -c 'import json,sys
d=json.load(sys.stdin)
for k in sys.argv[1].split("."): d=d[int(k)] if isinstance(d,list) else d.get(k,"")
print(d if isinstance(d,str) else json.dumps(d))' "$1" 2>/dev/null; }
web_do() { web_curl /api/do -H 'Content-Type: application/json' -H 'X-NuubOS: 1' -H "Origin: https://$(qa_host)" --data-binary @-; }
r="$(printf '{"op":"theme.duplicate","id":"matcha","name":"QA Studio Trip"}' | web_do)"
id="$(printf '%s' "$r" | j id)"
case "$id" in *qa-studio-trip*) qa_ok "duplicated as $id";; *) qa_bad "duplicate: $(printf '%s' "$r" | head -c 200)"; qa_done;; esac
qa_restore "nuubos-themectl select '$user' '$was' >/dev/null; nuubos-themectl remove '$id' >/dev/null; rm -rf '/userdata/themes-edit/$id' '/userdata/themes/inbox/$id.nuubtheme' /userdata/themes/exports/$id-*.nuubtheme"
# The picture, like the page uploads it (16 x 16 PNG).
python3 -I -c 'import struct,sys,zlib
c=lambda t,d: struct.pack(">I",len(d))+t+d+struct.pack(">I",zlib.crc32(t+d))
open(sys.argv[1],"wb").write(b"\x89PNG\r\n\x1a\n"+c(b"IHDR",struct.pack(">IIBBBBB",16,16,8,2,0,0,0))+c(b"IDAT",zlib.compress(b"".join(b"\0"+b"\x20\x90\xff"*16 for _ in range(16))))+c(b"IEND",b""))' "$w/pic.png"
put() { # DIR NAME FILE
    web_curl "/api/upload?dir=$1&name=$2&replace=1&mkdirs=1" -X PUT -H 'X-NuubOS: 1' -H "Origin: https://$(qa_host)" -T "$3" -o /dev/null -w '%{http_code}'
}
code="$(put "/userdata/themes-edit/$id" "img/qa-trip.png" "$w/pic.png")"
check "picture uploaded (got $code)" test "$code" = 200
src() { web_curl "/api/get?t=theme_source&id=$id&open=1" | j json; }
src > "$w/src.json"
edit() { # NAME: the theme with the picture and this name
    python3 -I -c 'import json,sys
o=json.load(open(sys.argv[1])); o["name"]=sys.argv[3]; o.setdefault("components",{})["background"]={"variant":"image","image":"img/qa-trip.png"}
print(json.dumps({"op":"theme.edit","id":sys.argv[2],"json":json.dumps(o)}))' "$w/src.json" "$id" "$1" | web_do
}
r="$(edit 'QA First')"
check "first save compiles" test "$(printf '%s' "$r" | j ok)" = true || qa_log "$(printf '%s' "$r" | head -c 300)"
r="$(printf '{"op":"theme.version_save","id":"%s","name":"QA first"}' "$id" | web_do)"
check "version saved" test "$(printf '%s' "$r" | j ok)" = true
r="$(edit 'QA Second')"
stamp="$(web_curl "/api/get?t=theme_versions&id=$id" | python3 -I -c 'import json,sys
v=json.load(sys.stdin).get("version",[])
if v and isinstance(v[0],str): v=[v]
print(next((x[0] for x in v if len(x)>2 and x[2]=="QA first"),""))')"
check "version listed by its name" test -n "$stamp"
r="$(printf '{"op":"theme.version_restore","id":"%s","stamp":"%s"}' "$id" "$stamp" | web_do)"
name="$(src | j name)"
check "version brought back (name now: $name)" test "$name" = "QA First"
r="$(printf '{"op":"theme.version_remove","id":"%s","stamp":"%s"}' "$id" "$stamp" | web_do)"
check "version removed" test "$(printf '%s' "$r" | j ok)" = true
r="$(printf '{"op":"theme.export","id":"%s"}' "$id" | web_do)"
path="$(printf '%s' "$r" | j path)"
web_curl "/api/download?p=$path" -o "$w/$id.nuubtheme"
check "export holds the picture" python3 -I -c 'import sys,zipfile
n=zipfile.ZipFile(sys.argv[1]).namelist()
sys.exit(not (any(x.endswith("theme.json") for x in n) and any(x.endswith("img/qa-trip.png") for x in n)))' "$w/$id.nuubtheme"
remote "nuubos-themectl select '$user' '$was' >/dev/null; nuubos-themectl remove '$id' >/dev/null; rm -rf '/userdata/themes-edit/$id'" </dev/null
check "deleted" remote "! test -e '/userdata/themes/$id'"
code="$(put /userdata/themes/inbox "$id.nuubtheme" "$w/$id.nuubtheme")"
check "file uploaded (got $code)" test "$code" = 200
n="$(web_curl '/api/get?t=theme_inbox' | grep -c "$id.nuubtheme")"
check "the file is seen in the inbox" test "$n" -ge 1
r="$(printf '{"op":"theme.import","file":"%s.nuubtheme"}' "$id" | web_do)"
check "imported" test "$(printf '%s' "$r" | j ok)" = true || qa_log "$(printf '%s' "$r" | head -c 300)"
check "in use, with its picture, the file gone" remote "nuubos-themectl selected '$user' | grep -qx 'id=$id' && test -s '/userdata/themes/$id/img/qa-trip.png' && ! test -e '/userdata/themes/inbox/$id.nuubtheme'"
qa_done
