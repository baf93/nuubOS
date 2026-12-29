#!/usr/bin/env bash
# Temporary "QA" profile (docs/dev/qa.md, safety rule 2): tests that launch
# games or write per-user data run in it, never in the user's profile.
# State in $QA_RUN/qa-profile: orig=<id> qa=<id> (+ the config values the
# switch changes, restored on teardown).

qa_profile_setup() {
    local st orig def mode out qa
    st="$(remote 'nuubos-usersctl status')"
    orig="$(echo "$st" | kv active)"
    def="$(echo "$st" | kv default_user)"
    mode="$(echo "$st" | kv login_mode)"
    [ -n "$orig" ] || { echo "no active profile"; return 1; }
    qa_idle || { echo "console busy"; return 1; }
    # A console with its own test profile (NUUBOS_QA_USER, the CubeXX): that
    # one, and it stays. Never the one in use, which is somebody's.
    qa="${NUUBOS_QA_USER:-}"
    if [ -n "$qa" ]; then
        [ "$qa" != "$orig" ] && echo "$st" | grep -q "^user=$qa	QA	" || { echo "$qa is not a free profile called QA"; return 1; }
    else
        out="$(remote 'nuubos-usersctl create QA')"
        qa="$(echo "$out" | sed -n 's/^OK //p')"
        [ -n "$qa" ] || { echo "create failed: $out"; return 1; }
    fi
    printf 'orig=%s\nqa=%s\ndefault=%s\nmode=%s\nkeep=%s\n' "$orig" "$qa" "$def" "$mode" "${NUUBOS_QA_USER:+1}" > "$QA_RUN/qa-profile"
    out="$(remote "nuubos-usersctl activate $qa")"
    [ "$out" = OK ] || { echo "activate failed: $out"; return 1; }
    echo "QA profile $qa active (user profile $orig kept untouched)"
    printf 'qa-profile: temporary profile QA %s, removed at the end (kept with NUUBOS_QA_USER); %s reactivated\n' "$qa" "$orig" >> "$QA_RUN/touched.txt"
}

qa_profile_id() { kv qa < "$QA_RUN/qa-profile"; }

qa_profile_teardown() {
    local orig qa def mode out
    [ -f "$QA_RUN/qa-profile" ] || return 0
    orig="$(kv orig < "$QA_RUN/qa-profile")"
    qa="$(kv qa < "$QA_RUN/qa-profile")"
    def="$(kv default < "$QA_RUN/qa-profile")"
    mode="$(kv mode < "$QA_RUN/qa-profile")"
    # Never switch away under a running game (a test session is killed by
    # its own test; if something still runs, wait a little).
    for _ in 1 2 3 4 5 6; do qa_idle && break; sleep 5; done
    out="$(remote "nuubos-usersctl activate $orig")"
    [ "$out" = OK ] || { echo "reactivate $orig failed: $out"; return 1; }
    [ -n "$def" ] && remote "nuubos-usersctl set-default $def" >/dev/null
    [ -n "$mode" ] && remote "nuubos-usersctl set-login-mode $mode" >/dev/null
    if [ "$(kv keep < "$QA_RUN/qa-profile")" = 1 ]; then
        rm -f "$QA_RUN/qa-profile"
        echo "QA profile kept, $orig active again"
        return 0
    fi
    out="$(remote "nuubos-usersctl delete $qa")"
    [ "$out" = OK ] || { echo "delete $qa failed: $out"; return 1; }
    remote "[ ! -e /userdata/users/$qa ]" || { echo "/userdata/users/$qa still there"; return 1; }
    rm -f "$QA_RUN/qa-profile"
    echo "QA profile removed, $orig active again"
}

# qa_in_qa_profile: the active profile is the runner's QA profile (guard
# before any per-profile setting change).
qa_in_qa_profile() {
    [ -f "$QA_RUN/qa-profile" ] || return 1
    [ "$(remote 'nuubos-usersctl status' | kv active)" = "$(qa_profile_id)" ]
}

# qa_profile_ensure: before every test that needs it; back in the QA profile when
# a restart left the default one active. Fails rather than let a test run elsewhere.
qa_profile_ensure() {
    qa_in_qa_profile && return 0
    [ -f "$QA_RUN/qa-profile" ] && qa_idle || { echo "no QA profile, or console busy"; return 1; }
    echo "QA profile not active any more, activated again: $(remote "nuubos-usersctl activate $(qa_profile_id)")"
    sleep 1
    qa_in_qa_profile
}

# qa_emu_overlay_on: emud measures fps only with the performance overlay on;
# turned on in the QA profile only (it goes away with the profile).
qa_emu_overlay_on() {
    qa_in_qa_profile || { echo "not in the QA profile: refusing to change settings"; return 1; }
    remote 'nuubos-emuctl set overlay 1' | grep -q '^OK'
}
