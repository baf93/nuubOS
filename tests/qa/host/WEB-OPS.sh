# title: Web Administration: every action (from api.rs) reaches the right service, bad values refused
# level: nightly
# layer: H
# timeout: 300
# covers: web.op:* web.topic:status web.topic:system web.topic:audio web.topic:users web.topic:localization web.topic:regional web.topic:library web.topic:jobs web.topic:emu web.topic:emu_settings web.topic:timezones web.topic:keyboards web.topic:filters web.topic:systems web.topic:remote web.topic:password web.topic:ssh_keys web.topic:sync web.topic:tailscale web.topic:zerotier web.topic:scraper web.topic:bios web.topic:storage web.topic:media web.topic:shares web.topic:recovery web.topic:roots web.topic:update web.topic:ra web.topic:themes web.topic:display web.topic:avatars web.topic:games web.topic:search web.topic:details web.topic:game_settings web.topic:system_settings web.topic:files web.topic:theme_source web.topic:theme_versions web.topic:theme_inbox
# The admind host build: .cache/nuubos/qa-host-target (built in the container,
# docs/dev/qa.md "Host builds"); NUUBOS_ADMIND overrides it.
ad="${NUUBOS_ADMIND:-$REPO/.cache/nuubos/qa-host-target/release/nuubos-admind}"
[ -x "$ad" ] || qa_skip "no host build of nuubos-admind ($ad)"
[ "$ad" -nt "$REPO/package/nuubos/nuubos-remote/src/admind/api.rs" ] || qa_log "WARNING: the admind host build is older than api.rs: rebuild it"
# The op list must be the inventory's: then "covers: web.op:*" is exact.
diff <(python3 "$QA_ROOT/host/web_ops.py" --list | sort) <(python3 -I "$QA_ROOT/coverage/inventory.py" | sed -n 's/^web.op://p' | sort) > "$QA_RUN/web-ops.listdiff"
check "web_ops.py and the inventory list the same actions" test ! -s "$QA_RUN/web-ops.listdiff"
NUUBOS_ADMIND="$ad" python3 "$QA_ROOT/host/web_ops.py" > "$QA_RUN/web-ops.txt" 2>&1
rc=$?
# Topics it cannot fake (D-Bus) must be covered by WEB-2 on the console;
# every topic it passes must be in its own covers line (kept in sync).
w2="$(sed -n 's/^# covers: //p' "$QA_ROOT/web/WEB-2.sh")"; me="$(sed -n 's/^# covers: //p' "$QA_ROOT/host/WEB-OPS.sh")"
for t in $(sed -n 's/^skip topic \([a-z_]*\):.*/\1/p' "$QA_RUN/web-ops.txt"); do
    case " $w2 " in *" web.topic:$t "*) ;; *) qa_bad "topic $t: not faked here and not covered by WEB-2" ;; esac
done
for t in $(sed -n 's/^covered web.topic://p' "$QA_RUN/web-ops.txt"); do
    case " $me " in *" web.topic:$t "*) ;; *) qa_bad "topic $t passes but is missing from this test's covers line" ;; esac
done
grep -E '^FAIL' "$QA_RUN/web-ops.txt" | while IFS= read -r l; do qa_bad "${l#FAIL }"; done
qa_log "$(tail -n1 "$QA_RUN/web-ops.txt")"
[ $rc = 0 ] || QA_FAILED=1
qa_done
