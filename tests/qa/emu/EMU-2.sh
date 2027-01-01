# title: Every bundled core runs a real game (per-game core override in the QA profile)
# level: rc
# layer: D
# needs: qa-profile fixtures
# timeout: 2400
# covers: daemon:emud:GAME_SET daemon:emud:GAME_RESET daemon:emud:GAME_SETTINGS
qa_require_idle
check "performance overlay on in the QA profile (emud measures fps only then)" qa_emu_overlay_on || qa_done
cores="$(remote 'ls /usr/lib/libretro/ /usr/lib/nuubos/standalone/' | sed -n 's/_libretro\.so$//p; /_standalone$/p')"
conf="$REPO/package/nuubos/nuubos-emulation/src/cores.conf"
tested="" untested=""
while IFS='|' read -r sys list <&3; do
    case "$sys" in ''|'#'*) continue ;; esac
    # A test game of the system first, else one of the console's own.
    game="$(qa_fixture_games "$sys" | head -n1 | cut -f1)"
    [ -n "$game" ] || game="$(remote "nuubos-libraryctl games system:$sys" | sed -n 's/^game=//p' | head -n1 | cut -f1)"
    for core in $(tr ',' ' ' <<<"$list"); do
        grep -qx "$core" <<<"$cores" || continue
        # Mupen64Plus-Next does not boot recent libdragon homebrew (the N64
        # test game; wiki Known Issues): one of the console's games for it.
        g="$game"
        if [ "$core" = mupen64plus_next_nuubos ]; then
            g="$(remote "nuubos-libraryctl games system:$sys" | sed -n 's/^game=//p' | head -n1 | cut -f1)"
        fi
        if [ -z "$g" ]; then untested="$untested $core($sys)"; continue; fi
        if qa_bios_missing "$sys"; then untested="$untested $core($sys:no-BIOS)"; continue; fi
        case " $tested " in *" $core "*) continue ;; esac
        [ -z "${QA_CORES:-}" ] || grep -qw "$core" <<<"$QA_CORES" || continue   # only these, by hand
        qa_require_idle
        remote "nuubos-emuctl game-set $g $sys core $core" >/dev/null
        # Before the launch: the game may learn it needs the full clock during this very run.
        step="$(remote "sed -n 's/^cpu_step=//p' /userdata/users/$(qa_profile_id)/appdata/nuubos-emulation/games/$g.conf 2>/dev/null")"
        out="$(remote "nuubos-emuctl launch $g new")"
        fps=0 run=0
        for i in $(seq 1 25); do
            st="$(remote 'nuubos-emuctl status')"
            if [ "$(kv state <<<"$st")" = running ]; then
                fps="$(kv fps <<<"$st")"; [ "${fps%.*}" -gt 0 ] 2>/dev/null && run=$((run+1))
                [ "$run" -ge 4 ] && break
            fi
            sleep 1
        done
        real="$(kv core <<<"$st")"
        check "$core on $sys (fps $fps, running core ${real:-?})" test "$run" -ge 4 -a "${real%_libretro*}" = "$core"
        # Input latency (docs/dev/input.md): automatic frame delay on every
        # system; Mesa's commit-first swap only on the light ones listed in emud
        # (others repeat frames with it, 2026-12-08 / 2026-12-12).
        # (RetroArch's settings: nothing to read for a standalone emulator.)
        if [ "$run" -ge 4 ] && [ "$core" = "${core%_standalone}" ]; then
            fda="$(remote "sed -n 's/^video_frame_delay_auto = //p' /run/nuubos/emulation/session.cfg" | tail -n1)"
            # On the minimal stack our compositor starts the frames late
            # already (late-frames): RetroArch must not delay them again.
            late="$(remote '[ -e /run/nuubos/wayland-runtime/late-frames ] && echo false || echo true' | tail -n1)"
            check "$sys: automatic frame delay $late (got ${fda:-none})" test "$fda" = "\"$late\""
            swap="$(remote 'p=$(pidof retroarch | cut -d" " -f1); tr "\0" "\n" < /proc/$p/environ' | sed -n 's/^NUUBOS_SWAP_WAIT_AFTER=//p')"
            # Only the light systems of emud's commit_first_system().
            case "$sys" in
                nes|fds|gb|gbc|gba|megaduck|pokemini|supervision|mastersystem|gamegear|sg1000|megadrive|pcengine|pcecd|ngp|wonderswan|lynx|virtualboy|msx|coleco|intellivision|vectrex|channelf|odyssey2|atari2600|atari5200|atari7800|zxspectrum|amstradcpc|gamate|gamecom|pico8|tic80|lutro) want=1 ;;
                *) want="" ;;
            esac
            check "$sys: commit-first swap ${want:-off} (got ${swap:-off})" test "$swap" = "$want"
            # Vulkan swap chain (emud gpu_heavy_core, docs/dev/input.md): two
            # images, four on Flycast/PPSSPP/NDS, three on Amiga and on games that
            # needed the full clock before; GL sessions RetroArch's 3 (with
            # 2 its Wayland GL context waits every frame: no fast-forward).
            imgs="$(remote "sed -n 's/^video_max_swapchain_images = //p' /run/nuubos/emulation/session.cfg" | tail -n1)"
            drv="$(remote "sed -n 's/^video_driver = //p' /run/nuubos/emulation/session.cfg" | tail -n1)"
            case "$drv:$core" in
                '"vulkan"':flycast*|'"vulkan"':ppsspp*) want='"4"' ;;
                '"vulkan"':puae*) want='"3"' ;;
                '"vulkan"':melonds*|'"vulkan"':arq_nds) want='"4"' ;; # uneven pictures from the video thread
                # An ARQ core on a system that starts at the full clock (emud full_clock_system).
                '"vulkan"':arq_sat|'"vulkan"':arq_dc|'"vulkan"':arq_m68k) want='"3"' ;;
                '"vulkan"':*) want='"2"'; [ "$step" = 2 ] && want='"3"'
                    # CRT look or a shader of the user's: 3 too (30 fps with 2, EMU-1).
                    remote 'tr "\0" "\n" < /proc/$(pidof retroarch | cut -d" " -f1)/environ' | grep -qxE 'NUUBOS_PICTURE_FILTER=(crt|custom)' && want='"3"' ;;
                *) want='"3"' ;;
            esac
            check "$sys: swap chain images ${want:-none} (got ${imgs:-none})" test "$imgs" = "$want"
        fi
        remote 'nuubos-emuctl quit' >/dev/null
        for _ in $(seq 1 20); do qa_idle && break; sleep 1; done
        remote "nuubos-emuctl game-reset $g" >/dev/null
        tested="$tested $core"
    done
done 3< "$conf"
echo "$tested" | tr ' ' '\n' | sed '/^$/d' | sort -u > "$QA_RUN/emu2-cores.txt"
qa_log "cores tested: $(wc -l < "$QA_RUN/emu2-cores.txt")"
[ -n "$untested" ] && qa_log "no game on this console for:$untested"
qa_done
