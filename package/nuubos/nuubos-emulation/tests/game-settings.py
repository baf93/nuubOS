#!/usr/bin/env python3
# Host test: nuubos-emud per-game overrides (EPIC-018), user-key restore,
# screenshots (EPIC-021), achievements session keys (EPIC-017), the user's
# emulation settings, slot rotation, resume/start modes and the session
# shader (pixel perfect, CRT, bezels), downloaded emulators, cheats and
# netplay (Host Game relaunch, LAN discovery), driving
# the real libraryd and emud with a fake RetroArch that, like the real one,
# saves its whole configuration on exit.
# Run: python3 package/nuubos/nuubos-emulation/tests/game-settings.py
import json, os, re, socket, subprocess, sys, tempfile, time, threading

here = os.path.dirname(os.path.abspath(__file__))
pkg = os.path.join(here, '..', 'src')
lib = os.path.join(here, '..', '..', 'nuubos-library', 'src')
notify_h = os.path.join(here, '..', '..', 'nuubos-notify', 'src', 'notify.h')
t = tempfile.mkdtemp()
run, ud, share, state = t + '/run', t + '/userdata', t + '/share', t + '/state/users'
emu_share, cores = t + '/emushare', t + '/cores'
user = 'aaaaaaaa-aaaa-aaaa-aaaa-aaaaaaaaaaaa'
for d in (run + '/user', ud + '/roms/snes', ud + '/roms/psx', ud + '/roms/nes', ud + '/roms/amiga', ud + '/roms/geolith', ud + '/roms/dreamcast', ud + '/roms/psp/HomeBrew', ud + '/roms/zxspectrum', ud + '/roms/nds', ud + '/roms/j2me', ud + '/bios', share, share + '/applications', emu_share + '/shaders', emu_share + '/pico8', emu_share + '/freej2me', cores,
          state + '/' + user + '/secrets', t + '/inc/nuubos'):
    os.makedirs(d, exist_ok=True)
open(emu_share + '/pico8/README.txt', 'w').write('PICO-8 readme\n')
open(share + '/applications/pico8_splore.app', 'w').write(open(os.path.join(here, '..', 'src', 'app', 'pico8_splore.app')).read())
open(share + '/systems.conf', 'w').write(open(lib + '/systems.conf').read())
open(run + '/user/active', 'w').write(user + '\n')
open(run + '/ui-ready', 'w').write('')
open(ud + '/roms/snes/Mario.sfc', 'w').write('x' * 64)
# An alias folder (superfamicom = snes) for save_sort folder.
os.makedirs(ud + '/roms/superfamicom', exist_ok=True)
open(ud + '/roms/superfamicom/Yoshi.sfc', 'w').write('y' * 64)
open(ud + '/roms/psx/Crash.chd', 'w').write('x' * 64)
open(ud + '/roms/amiga/Disk.adf', 'w').write('x' * 64)
open(ud + '/roms/amiga/Whd.lha', 'w').write('x' * 64)
open(ud + '/roms/geolith/Neo.neo', 'w').write('x' * 64)
open(ud + '/roms/dreamcast/Taxi.chd', 'w').write('x' * 64)
open(ud + '/roms/psp/HomeBrew/EBOOT.PBP', 'w').write('x' * 64)
open(ud + '/roms/zxspectrum/Miner.tzx', 'w').write('x' * 64)
open(ud + '/roms/nds/Kart.nds', 'w').write('x' * 64)
open(ud + '/roms/j2me/QA.jar', 'w').write('x' * 64)
open(emu_share + '/freej2me/freej2me_plus-lr.jar', 'w').write('jar')
# NES: a PAL-only dump (its headerless CRC32 in nes-pal.conf) and another.
import zlib
nes_header = b'NES\x1a\x02\x01\x01' + b'\0' * 9
open(ud + '/roms/nes/Pal.nes', 'wb').write(nes_header + b'P' * 4096)
open(ud + '/roms/nes/Ntsc.nes', 'wb').write(nes_header + b'N' * 4096)
open(emu_share + '/cores.conf', 'w').write('snes|snes9x,bsnes,missing\npsx|pcsx_rearmed\nnes|fceumm\nn64|parallel_n64\ndreamcast|flycast_nuubos\namiga|puae\ngeolith|geolith\npsp|ppsspp_nuubos,ppsspp_standalone\nzxspectrum|fuse\nnds|melonds_nuubos\npico8|pico8_native,fake08_nuubos\nj2me|freej2me_plus,fceumm\n')
for c in ('snes9x', 'bsnes', 'pcsx_rearmed', 'fceumm', 'parallel_n64', 'flycast_nuubos', 'puae', 'geolith', 'ppsspp_nuubos', 'fuse', 'melonds_nuubos', 'fake08_nuubos', 'freej2me_plus'):
    open(cores + '/%s_libretro.so' % c, 'w').write('')
open(emu_share + '/retroarch.cfg', 'w').write(
    'aspect_ratio_index = "22"\nvideo_smooth = "false"\nvideo_shader_enable = "true"\n'
    'cheevos_enable = "false"\nmenu_driver = "ozone"\n')
open(emu_share + '/retroarch-core-options.cfg', 'w').write('')
open(emu_share + '/nes-pal.conf', 'w').write('# comment\n%08x Pal (Europe)\n' % zlib.crc32(b'P' * 4096))
open(emu_share + '/shaders/global.glslp', 'w').write('')
open(emu_share + '/shaders/global.slangp', 'w').write('shaders = "1"\n')
open(emu_share + '/shaders/global-1.glslp', 'w').write('shader0 = "old.glsl"\n')
open(emu_share + '/display.conf', 'w').write('snes|crt\n')
open(emu_share + '/bezels.conf', 'w').write('# x\nnes|#111111|-|plain|dpad|ab|-|-\nsnes|#97959c|-|plain|dpad|abxy|#6d62ae|-\n')
open(emu_share + '/libretro.conf', 'w').write('snes|Nintendo - Super Nintendo Entertainment System\nj2me|Mobile - J2ME\n')
# Core-info: snes9x and a downloaded core for SNES, another for GBA only.
info = t + '/info'
os.makedirs(info)
for c, db, name in (('snes9x', 'Nintendo - Super Nintendo Entertainment System', 'Snes9x'),
                    ('mesen-s', 'Nintendo - Super Nintendo Entertainment System|Nintendo - Game Boy', 'Mesen-S'),
                    ('gpsp', 'Nintendo - Game Boy Advance', 'gpSP'),
                    ('needsgl', 'Nintendo - Super Nintendo Entertainment System', 'Needs GL'),
                    ('listed', 'Nintendo - Super Nintendo Entertainment System', 'Listed'),
                    ('ppsspp_nuubos', 'Sony - PlayStation Portable', 'PPSSPP-nuubOS'),
                    ('flycast_nuubos', 'Sega - Dreamcast', 'Flycast-nuubOS'),
                    ('freej2me_plus', 'Mobile - J2ME', 'FreeJ2ME-Plus')):
    open('%s/%s_libretro.info' % (info, c), 'w').write('display_name = "%s (%s)"\ncorename = "%s"\ndatabase = "%s"\n' % (db, name, name, db))
# Downloaded cores are real shared objects (emud reads their libraries,
# core-check.h, GitHub #22): needsgl needs a library the system lacks,
# listed is in unsupported-cores.conf.
os.makedirs(ud + '/retroarch/cores')
open(t + '/core.c', 'w').write('int retro_api_version(void) { return 1; }\n')
open(t + '/libnuubosmissing.c', 'w').write('int nuubos_missing(void) { return 0; }\n')
subprocess.check_call(['gcc', '-shared', '-fPIC', t + '/libnuubosmissing.c', '-o', t + '/libnuubosmissing.so'])
for c in ('mesen-s', 'gpsp', 'listed'):
    subprocess.check_call(['gcc', '-shared', '-fPIC', t + '/core.c', '-o', ud + '/retroarch/cores/%s_libretro.so' % c])
subprocess.check_call(['gcc', '-shared', '-fPIC', t + '/core.c', '-L' + t, '-Wl,--no-as-needed', '-lnuubosmissing',
                       '-o', ud + '/retroarch/cores/needsgl_libretro.so'])
open(emu_share + '/unsupported-cores.conf', 'w').write('# comment\nlisted  # does not run\n')
# The ports' desktop GL libraries in /usr/lib (gl-nuubos-shim) do not make
# a desktop GL core runnable: core-check.h on its own, whatever the host has.
open(t + '/libGL.c', 'w').write('int glx_stub(void) { return 0; }\n')
subprocess.check_call(['gcc', '-shared', '-fPIC', t + '/libGL.c', '-Wl,-soname,libGL.so.1', '-o', t + '/libGL.so.1'])
subprocess.check_call(['gcc', '-shared', '-fPIC', t + '/core.c', t + '/libGL.so.1', '-Wl,--no-as-needed',
                       '-o', t + '/deskgl_libretro.so'])
open(t + '/cc.c', 'w').write('#include <stdio.h>\n#include "core-check.h"\nint main(int c, char **v)'
                             ' { (void)c; printf("%d%d\\n", core_libraries_present(v[1]),'
                             ' core_libraries_present(v[2])); return 0; }\n')
subprocess.check_call(['gcc', '-std=c11', '-D_GNU_SOURCE', '-DSHARE_DIR="/nonexistent"', '-I' + pkg, t + '/cc.c', '-o', t + '/cc'])
core_check = subprocess.run([t + '/cc', t + '/deskgl_libretro.so', ud + '/retroarch/cores/gpsp_libretro.so'],
                            capture_output=True, text=True).stdout.strip()
# Cheats: the user's own file, the collection's of the same title.
coll = ud + '/cheats/libretro/Nintendo - Super Nintendo Entertainment System'
os.makedirs(ud + '/cheats/snes')
os.makedirs(ud + '/cheats/libretro')
cht = 'cheats = 3\n\ncheat0_desc = "Lives"\ncheat0_code = "7E0DBE:09"\ncheat0_enable = true\n\ncheat1_desc = "Coins"\ncheat1_code = "7E0DBF:63"\ncheat1_enable = false\n\ncheat2_code = "7E0019:02"\n'
# The collection: an archive and its index (nuubos-libretroctl); emud
# extracts the game's files.
import zipfile
with zipfile.ZipFile(ud + '/cheats/libretro/cheats.zip', 'w') as z:
    for n in ('Mario (USA).cht', 'Mario (USA) (Game Genie).cht', 'Mario (Demo).cht', 'Zelda (USA).cht'):
        z.writestr('Nintendo - Super Nintendo Entertainment System/' + n, cht)
    z.writestr('Nintendo - Game Boy/Mario (USA).cht', cht)
open(ud + '/cheats/libretro/index.txt', 'w').write(''.join(
    'Nintendo - Super Nintendo Entertainment System/%s\n' % n
    for n in ('Mario (USA).cht', 'Mario (USA) (Game Genie).cht', 'Mario (Demo).cht', 'Zelda (USA).cht'))
    + 'Nintendo - Game Boy/Mario (USA).cht\n')
open(ud + '/cheats/snes/Mario.cht', 'w').write(cht)
for h in ('notify.h', 'platform.h'):
    open(t + '/inc/nuubos/' + h, 'w').write(open(os.path.join(os.path.dirname(notify_h), h)).read())

# A standalone emulator (nightly 4): speaks RetroArch's stdin commands,
# gets the session's folders in NUUBOS_* (emud exec_session).
sa_dir = t + '/standalone'
os.makedirs(sa_dir)
os.makedirs(emu_share + '/standalone')
open(emu_share + '/standalone/ppsspp_standalone.info', 'w').write('display_name = "Sony - PlayStation Portable (PPSSPP Standalone)"\ncorename = "PPSSPP-nuubOS"\nnuubos_video_driver = "vulkan"\nnuubos_video_setting = "ppsspp.ini GraphicsBackend"\nnuubos_frameskip = "auto"\n')
open(emu_share + '/standalone/flycast_standalone.info', 'w').write('display_name = "Sega - Dreamcast/NAOMI (Flycast Standalone)"\ncorename = "Flycast-nuubOS"\nnuubos_state_magic = "FLYSAVE1"\nnuubos_state_core = "flycast_nuubos"\nnuubos_frameskip = "off"\n')
open(sa_dir + '/ppsspp_standalone', 'w').write(r'''#!/bin/sh
env | grep -E '^(NUUBOS_|SDL_GAMECONTROLLERCONFIG=)' | sort > "%s/sa-env.part"
T="%s"; echo "$*" > "$T/sa-args"; mv "$T/sa-env.part" "$T/sa-env" # whole or not there
while read -r line; do
  case "$line" in
    SAVE_STATE_SLOT*) n=${line#SAVE_STATE_SLOT }; f="$NUUBOS_STATE_BASE.state$n"
      [ "$n" = 0 ] && f="$NUUBOS_STATE_BASE.state"; [ "$n" = -1 ] && f="$NUUBOS_STATE_BASE.state.auto"
      printf S > "$f"; echo "SAVE_STATE_SLOT $n OK" ;;
    SET_PAUSED*) echo "$line" ;;
    QUIT) break ;;
  esac
done
exit 0
''' % (t, t))
os.chmod(sa_dir + '/ppsspp_standalone', 0o755)
import shutil, zlib
shutil.copy(sa_dir + '/ppsspp_standalone', sa_dir + '/flycast_standalone')

fake = t + '/retroarch'
open(fake, 'w').write(r'''#!/bin/sh
T="%s"; echo "$*" > "$T/args.part"
cfg=""; app=""; core=""
for a in "$@"; do base=$a; done
base=${base##*/}; base=${base%%.*}
while [ $# -gt 0 ]; do
  case "$1" in --config) cfg="$2"; shift;; --appendconfig) app="$2"; shift;; -L) core="$2"; shift;; esac
  shift
done
T="%s"; echo "$core" > "$T/launched-core.part"; mv "$T/launched-core.part" "$T/launched-core"
echo "${NUUBOS_RA_RENDER_HEIGHT:-}" > "%s/render-height"
echo "${NUUBOS_STATE_CORE:-}" > "$T/state-core"
echo "${NUUBOS_RA_BEZEL:-}" > "%s/bezel"
echo "${NUUBOS_RA_BEZEL_CONSOLE:-}" > "$T/bezel-console"
if [ -n "${NUUBOS_RA_THEME_BEZEL:-}" ]; then cp "$NUUBOS_RA_THEME_BEZEL" "%s/theme-bezel"; else rm -f "%s/theme-bezel"; fi
echo "${NUUBOS_RA_PIXEL_CROP:-}" > "%s/pixel-crop"
echo "${NUUBOS_RA_FILTER:-}" > "%s/ra-filter"
T="%s"; cp "$app" "$T/last-session.cfg.part"; mv "$T/last-session.cfg.part" "$T/last-session.cfg"
mv "$T/args.part" "$T/args" # whole, and the last one: when it is there, all are
grep -q -- '--host' "%s/args" && { echo "NETPLAY hosting"; echo "NETPLAY joined bob"; }
shots=$(sed -n 's/^screenshot_directory = "\(.*\)"/\1/p' "$app")
states=$(sed -n 's/^savestate_directory = "\(.*\)"/\1/p' "$app")
while read -r line; do
  case "$line" in
    SCREENSHOT) printf 'PNG' > "$shots/Mario-001.png" ;;
    CHEATS_LOAD*) echo "$line" >> "%s/cheats-loaded"; echo "CHEATS_LOAD OK" ;;
    NETPLAY_STOP) echo "NETPLAY_STOP OK"; echo "NETPLAY off" ;;
    SAVE_STATE_SLOT*) n=${line#SAVE_STATE_SLOT }; f="$states/$base.state$n"
      [ -e "$T/save-fails" ] && { echo SAVE_FAILED; echo "SAVE_STATE_SLOT $n FAILED"; continue; }
      grep -q freej2me_plus "$(dirname "$0")/launched-core" && { echo "SAVE_STATE_SLOT $n FAILED"; continue; }
      [ "$n" = 0 ] && f="$states/$base.state"; [ "$n" = -1 ] && f="$states/$base.state.auto"
      sleep 0.05; printf S > "$f"; echo "SAVE_STATE_SLOT $n OK" ;;
    QUIT) grep -q 'savestate_auto_save = "true"' "$app" && printf A > "$states/$base.state.auto"; break ;;
  esac
done
# config_save_on_exit: the appended keys end up in the user file.
awk -F' = ' 'NR==FNR{v[$1]=$0; next} ($1 in v){print v[$1]; delete v[$1]; next} {print} END{for(k in v) print v[k]}' "$app" "$cfg" > "$cfg.new" && mv "$cfg.new" "$cfg"
# A change the user made in RetroArch's menu during the session.
u="%s/ra-user-change"
[ -f "$u" ] && awk -F' = ' 'NR==FNR{v[$1]=$0; next} ($1 in v){print v[$1]; delete v[$1]; next} {print} END{for(k in v) print v[k]}' "$u" "$cfg" > "$cfg.new" && mv "$cfg.new" "$cfg"
exit 0
''' % (t, t, t, t, t, t, t, t, t, t, t, t))
os.chmod(fake, 0o755)

common = ['-std=c11', '-D_GNU_SOURCE', '-Wall', '-Wextra', '-Werror', '-Wno-format-truncation',
          '-I' + t + '/inc', '-DRUN_ROOT="%s"' % run, '-DNUUBOS_NOTIFY_SOCKET="%s/notifyd.sock"' % run]
subprocess.check_call(['gcc'] + common + ['-DUSERDATA_ROOT="%s"' % ud, '-DSHARE_ROOT="%s"' % share,
                       lib + '/libraryd.c', '-o', t + '/libraryd', '-lpthread'])
subprocess.check_call(['gcc'] + common + ['-DUSERDATA="%s"' % ud, '-DSTATE_USERS="%s"' % state, '-DLAST_GAME_FILE="%s/last-game"' % t,
                       '-DSHARE_DIR="%s"' % emu_share, '-DBUNDLED_CORES="%s"' % cores,
                       '-DCORE_INFO_DIR="%s"' % info, '-DSTANDALONE_DIR="%s"' % sa_dir,
                       '-DRETROARCH_BIN="%s"' % fake, '-DHDMI_ENABLED="%s/hdmi-enabled"' % t,
                       '-DDRM_CLASS="%s/drm"' % t,
                       '-DPLATFORM_CONF="%s"' % os.path.join(here, '../../../../board/nuubos/platform/h700/rootfs-overlay/usr/lib/nuubos/platform.conf'),
                       '-DSAVES_MIN_FREE=(access("%s/card-full",F_OK)==0?~0ULL:0ULL)' % t,
                       '-DTHEMES_BUILTIN="%s/builtin-themes"' % t, '-DRENDER_NODE="%s/render-node"' % t,
                       pkg + '/emud.c', '-o', t + '/emud', '-lz'])

open(t + '/render-node', 'w').close()
# A 640x480 panel and a 1080p TV, switched with hdmi-enabled.
def screen(tv):
    for name, on, mode in (('DSI-1', not tv, '640x480'), ('HDMI-A-1', tv, '1920x1080')):
        os.makedirs(t + '/drm/card0-' + name, exist_ok=True)
        open(t + '/drm/card0-%s/enabled' % name, 'w').write('enabled\n' if on else 'disabled\n')
        open(t + '/drm/card0-%s/modes' % name, 'w').write(mode + '\n')
screen(False)
notes = []
ns = socket.socket(socket.AF_UNIX); ns.bind(run + '/notifyd.sock'); ns.listen(16)
def notifyd():
    while True:
        try:
            c, _ = ns.accept()
        except OSError:
            return
        notes.append(c.recv(4096).decode()); c.close()
threading.Thread(target=notifyd, daemon=True).start()

# A stand-in for RAOfflineProxy, as slow to start as the real one on the H700.
os.makedirs(t + '/py/raofflineproxy')
open(t + '/py/raofflineproxy/__init__.py', 'w').close()
open(t + '/py/raofflineproxy/main.py', 'w').write('''
import os, socket, time
time.sleep(1.5)
s = socket.socket(fileno=int(os.environ['RAOFFLINEPROXY_LISTEN_FD']))
s.settimeout(2)
up = os.getppid()
while os.getppid() == up:
    try: c, _ = s.accept()
    except TimeoutError: continue
    c.settimeout(5)
    try:
        if c.recv(64): c.sendall(b'here')
    except OSError: pass
    c.close()
''')
os.environ['PYTHONPATH'] = t + '/py'
procs = [subprocess.Popen([t + '/libraryd'], stderr=open(t + '/lib.log', 'w')),
         subprocess.Popen([t + '/emud'], stderr=open(t + '/emud.log', 'w'))]
fails = 0
def check(name, cond):
    global fails
    if not cond:
        print('[FAIL]', name); fails += 1

def cmd(sock, line, until=None):
    s = socket.socket(socket.AF_UNIX)
    for _ in range(50):
        try:
            s.connect(run + '/' + sock); break
        except OSError:
            time.sleep(0.1)
    s.sendall((line + '\n').encode()); s.settimeout(2); data = b''
    while True:
        try:
            chunk = s.recv(65536)
        except socket.timeout:
            break
        if not chunk: break
        data += chunk
        if data.endswith(b'end=1\n') or (until is None and data.endswith(b'\n') and not data.startswith((b'core=', b'state=', b'game=', b'user=', b'slots=', b'boot_screens=', b'available=', b'host='))):
            break
    s.close(); return data.decode()

def wait(cond, secs=5):
    end = time.time() + secs
    while time.time() < end:
        if cond(): return True
        time.sleep(0.05)
    return False

try:
    wait(lambda: 'games=4' in cmd('libraryd.sock', 'STATUS'))
    check('pico8 readme seeded by emud', wait(lambda: os.path.exists(ud + '/bios/pico-8/README.txt')
          and open(ud + '/bios/pico-8/README.txt').read() == 'PICO-8 readme\n'))
    check('splore app hidden without the user files', 'pico8_splore' not in cmd('libraryd.sock', 'STATUS'))
    game = [l for l in cmd('libraryd.sock', 'GAMES\tsystem:snes').splitlines() if l.startswith('game=')][0].split('=')[1].split('\t')[0]
    gs = cmd('emud.sock', 'GAME_SETTINGS\t%s\tsnes' % game)
    check('defaults', 'core=snes9x\n' in gs and 'core_override=\n' in gs and 'cores=snes9x,bsnes,mesen-s\n' in gs)
    check('match file name', cmd('libraryd.sock', 'MATCH\tmario.SFC') == 'OK %s\tsnes\n' % game)
    check('match without extension', cmd('libraryd.sock', 'MATCH\tMario.zip') == 'OK %s\tsnes\n' % game)
    check('match none', cmd('libraryd.sock', 'MATCH\tZelda.sfc').startswith('ERR'))
    check('reject unknown core', cmd('emud.sock', 'GAME_SET\t%s\tsnes\tcore\tmissing' % game).startswith('ERR'))
    check('a desktop GL core is not runnable through the ports\' GL shim (%s)' % core_check, core_check == '01')
    check('reject core that cannot run', cmd('emud.sock', 'GAME_SET\t%s\tsnes\tcore\tneedsgl' % game).startswith('ERR')
          and cmd('emud.sock', 'GAME_SET\t%s\tsnes\tcore\tlisted' % game).startswith('ERR'))
    check('reject bad aspect', cmd('emud.sock', 'GAME_SET\t%s\tsnes\taspect\t5:4' % game).startswith('ERR'))
    # Scaling a policy independent of aspect (shape), no
    # longer one of the aspect values ("integer" used to be).
    check('reject integer as aspect', cmd('emud.sock', 'GAME_SET\t%s\tsnes\taspect\tinteger' % game).startswith('ERR'))
    check('reject bad scaling', cmd('emud.sock', 'GAME_SET\t%s\tsnes\tscaling\tfit' % game).startswith('ERR'))
    check('set core', cmd('emud.sock', 'GAME_SET\t%s\tsnes\tcore\tbsnes' % game).startswith('OK'))
    check('set aspect', cmd('emud.sock', 'GAME_SET\t%s\tsnes\taspect\t4:3' % game).startswith('OK'))
    check('set filter', cmd('emud.sock', 'GAME_SET\t%s\tsnes\tfilter\tpixel' % game).startswith('OK'))
    # Emulation accuracy: a melonDS-nuubOS setting (stored for any game).
    check('accuracy not for snes9x', 'accuracy_supported=0\n' in gs and 'accuracy_default=fast\n' in gs)
    check('reject bad accuracy', cmd('emud.sock', 'GAME_SET\t%s\tsnes\taccuracy\tturbo' % game).startswith('ERR'))
    check('set accuracy', cmd('emud.sock', 'GAME_SET\t%s\tsnes\taccuracy\taccurate' % game).startswith('OK'))
    check('accuracy listed', 'accuracy=accurate\n' in cmd('emud.sock', 'GAME_SETTINGS\t%s\tsnes' % game))
    check('clear accuracy', cmd('emud.sock', 'GAME_SET\t%s\tsnes\taccuracy\t' % game).startswith('OK'))
    # Flycast: translucent sorting is its accuracy, per strip (Fast) by default.
    check('accuracy for flycast', 'accuracy_supported=1\naccuracy=\naccuracy_default=fast\n'
          in cmd('emud.sock', 'GAME_SETTINGS\t%s\tdreamcast' % game))
    # Nintendo 64 accessory (2026-10-21): Rumble Pak unless the game keeps
    # Controller Pak saves; only n64 games offer it.
    check('pak not for snes', 'pak_supported=0\n' in gs)
    check('pak offered for n64', 'pak_supported=1\npak=\n' in cmd('emud.sock', 'GAME_SETTINGS\t%s\tn64' % game))
    check('reject bad pak', cmd('emud.sock', 'GAME_SET\t%s\tn64\tpak\ttransfer' % game).startswith('ERR'))
    check('set controller pak', cmd('emud.sock', 'GAME_SET\t%s\tn64\tpak\tmemory' % game).startswith('OK')
          and 'pak=memory\n' in cmd('emud.sock', 'GAME_SETTINGS\t%s\tn64' % game))
    check('rumble is the default (stored empty)', cmd('emud.sock', 'GAME_SET\t%s\tn64\tpak\trumble' % game).startswith('OK')
          and 'pak=\n' in cmd('emud.sock', 'GAME_SETTINGS\t%s\tn64' % game))
    # 3D render resolution (2026-10-27): the cores with a 1x/2x option.
    check('resolution not for snes', 'resolution_supported=0\n' in gs)
    check('resolution auto for psx', 'resolution_supported=1\nresolution=\nresolution_default=auto\n'
          in cmd('emud.sock', 'GAME_SETTINGS\t%s\tpsx' % game))
    check('resolution native default for n64', 'resolution_supported=1\nresolution=\nresolution_default=1x\n'
          in cmd('emud.sock', 'GAME_SETTINGS\t%s\tn64' % game))
    check('reject bad resolution', cmd('emud.sock', 'GAME_SET\t%s\tpsx\tresolution\t4x' % game).startswith('ERR'))
    check('set resolution', cmd('emud.sock', 'GAME_SET\t%s\tpsx\tresolution\t2x' % game).startswith('OK')
          and 'resolution=2x\n' in cmd('emud.sock', 'GAME_SETTINGS\t%s\tpsx' % game))
    check('clear resolution', cmd('emud.sock', 'GAME_SET\t%s\tpsx\tresolution\t' % game).startswith('OK'))
    conf = open('%s/users/%s/appdata/nuubos-emulation/games/%s.conf' % (ud, user, game)).read()
    check('only overrides stored', conf == 'core=bsnes\naspect=4:3\nfilter=pixel\n')

    open(state + '/' + user + '/secrets/retroachievements.conf', 'w').write(
        'USERNAME=alice\nTOKEN=tok123\nENABLED=1\nHARDCORE=1\n')
    open(t + '/hdmi-enabled', 'w').write('enabled\n')
    # One-time core option updates: a key still at its old default moves to
    # the new one, a value the user chose is kept, each id runs once.
    open(emu_share + '/core-option-updates.conf', 'w').write(
        '# comment\nu1|opt_a|disabled|2\nu2|opt_b|disabled|enabled\n')
    radir = '%s/users/%s/appdata/retroarch' % (ud, user)
    os.makedirs(radir, exist_ok=True)
    open(radir + '/retroarch-core-options.cfg', 'w').write(
        'opt_a = "disabled"\nopt_b = "3"\nopt_c = "x"\n')
    # A core that lost its -nuubOS name (ParaLLEl N64, 2026-12-06): its
    # RetroArch folders move once; one already under the new name wins.
    for sub in ('config', 'config/remaps'):
        os.makedirs(radir + '/' + sub + '/ParaLLEl N64-nuubOS')
        open(radir + '/' + sub + '/ParaLLEl N64-nuubOS/old.cfg', 'w').write('')
    os.makedirs(radir + '/config/remaps/ParaLLEl N64')
    check('launch', cmd('emud.sock', 'LAUNCH\t' + game).startswith('OK'))
    check('renamed core folder moved', os.path.exists(radir + '/config/ParaLLEl N64/old.cfg')
          and not os.path.exists(radir + '/config/ParaLLEl N64-nuubOS'))
    check('renamed core folder kept when the new one exists',
          os.path.exists(radir + '/config/remaps/ParaLLEl N64-nuubOS/old.cfg')
          and os.listdir(radir + '/config/remaps/ParaLLEl N64') == [])
    opts = open(radir + '/retroarch-core-options.cfg').read()
    check('core option update applied', 'opt_a = "2"\n' in opts)
    check('user core option kept', 'opt_b = "3"\n' in opts and 'opt_c = "x"\n' in opts)
    check('core option updates recorded', open(radir + '/core-option-updates').read() == 'u1\nu2\n')
    check('core override used', wait(lambda: os.path.exists(t + '/launched-core')) and
          open(t + '/launched-core').read().strip().endswith('bsnes_libretro.so'))
    check('session cfg written', wait(lambda: os.path.exists(t + '/last-session.cfg') and
          'user_language =' in open(t + '/last-session.cfg').read()))
    sess = open(t + '/last-session.cfg').read()
    check('aspect in session', 'aspect_ratio_index = "0"' in sess and 'video_smooth = "false"' in sess and 'video_shader_enable = "false"' in sess)
    check('achievements in session', 'cheevos_token = "tok123"' in sess and 'cheevos_hardcore_mode_enable = "true"' in sess)
    # Hardcore: no save states, no fast-forward, no state at start or quit.
    check('hardcore no states', 'savestate_auto_save = "false"' in sess and 'savestate_auto_load = "false"' in sess
          and '--entryslot' not in open(t + '/args').read())
    check('hardcore in status', 'hardcore=1\n' in cmd('emud.sock', 'STATUS'))
    seen = len(notes)
    for line in ('SAVE_STATE', 'LOAD_STATE', 'SLOT\t+1', 'FAST_FORWARD'):
        check('hardcore refuses ' + line, cmd('emud.sock', line) == 'ERR hardcore\n')
    check('hardcore notified', wait(lambda: sum('game.hardcore' in n for n in notes[seen:]) == 4))
    check('hardcore STATES', 'hardcore=1\n' in cmd('emud.sock', 'STATES') and 'state=' not in cmd('emud.sock', 'STATES'))

    check('HDMI render height', open(t + '/render-height').read() == '720\n')
    check('screenshot accepted', cmd('emud.sock', 'SCREENSHOT').startswith('OK'))
    check('screenshot confirmed', wait(lambda: any('game.screenshot.saved' in n for n in notes)))
    check('quit', cmd('emud.sock', 'QUIT').startswith('OK'))
    check('idle again', wait(lambda: 'state=idle' in cmd('emud.sock', 'STATUS')))
    opts = open(radir + '/retroarch-core-options.cfg').read()
    open(radir + '/retroarch-core-options.cfg', 'w').write(opts.replace('opt_a = "2"', 'opt_a = "disabled"'))
    hsdir = '%s/users/%s/states/snes/' % (ud, user)
    check('hardcore quit saves no state', not os.listdir(hsdir))
    check('hardcore STATES by game', 'hardcore=1\n' in cmd('emud.sock', 'STATES\t' + game))
    check('hardcore refuses DELETE_STATE', cmd('emud.sock', 'DELETE_STATE\t0\t' + game) == 'ERR hardcore\n')
    check('hardcore refuses slot launch', cmd('emud.sock', 'LAUNCH\t%s\tslot:0' % game) == 'ERR hardcore\n')
    open(t + '/hdmi-enabled', 'w').write('disabled\n')
    ucfg = open('%s/users/%s/appdata/retroarch/retroarch.cfg' % (ud, user)).read()
    check('user aspect restored', 'aspect_ratio_index = "22"' in ucfg)
    check('user shader restored', 'video_shader_enable = "true"' in ucfg)
    check('token not left in USERDATA', 'tok123' not in ucfg)
    check('absent keys removed', 'cheevos_hardcore_mode_enable' not in ucfg and 'video_scale_integer' not in ucfg)
    check('unrelated keys kept', 'menu_driver = "ozone"' in ucfg)
    open(state + '/' + user + '/secrets/retroachievements.conf', 'w').write(
        'USERNAME=alice\nTOKEN=tok123\nENABLED=1\nHARDCORE=0\n')

    # PS1 resolution Auto: 1x on the panel, 2x on HDMI, a game's choice
    # wins; the user's core option comes back after the session.
    psx = [l for l in cmd('libraryd.sock', 'GAMES\tsystem:psx').splitlines() if l.startswith('game=')][0].split('=')[1].split('\t')[0]
    copts = radir + '/retroarch-core-options.cfg'
    def psx_session(hdmi):
        open(t + '/hdmi-enabled', 'w').write('enabled\n' if hdmi else 'disabled\n')
        ok = cmd('emud.sock', 'LAUNCH\t' + psx).startswith('OK')
        ok = ok and wait(lambda: 'state=running' in cmd('emud.sock', 'STATUS'))
        m = [l for l in open(copts).read().splitlines() if l.startswith('pcsx_rearmed_neon_enhancement_enable ')]
        cmd('emud.sock', 'QUIT')
        ok = ok and wait(lambda: 'state=idle' in cmd('emud.sock', 'STATUS'))
        return ok and m[0].split('"')[1] if m else None
    check('psx auto 1x on the panel', psx_session(False) == 'disabled')
    check('psx auto 2x on HDMI', psx_session(True) == 'enabled')
    check('psx user option restored', 'pcsx_rearmed_neon_enhancement_enable = "enabled"\n' not in open(copts).read())
    cmd('emud.sock', 'GAME_SET\t%s\tpsx\tresolution\t1x' % psx)
    check('psx game choice wins on HDMI', psx_session(True) == 'disabled')

    # ZX Spectrum: Fuse ignores the generic RetroPad, so port 1 defaults to
    # the Kempston joystick; a device the user picked stays.
    zx = [l for l in cmd('libraryd.sock', 'GAMES\tsystem:zxspectrum').splitlines() if l.startswith('game=')][0].split('=')[1].split('\t')[0]
    fcfg = radir + '/config/Fuse/Fuse.cfg'
    def zx_session():
        ok = cmd('emud.sock', 'LAUNCH\t' + zx).startswith('OK')
        ok = ok and wait(lambda: 'state=running' in cmd('emud.sock', 'STATUS'))
        cmd('emud.sock', 'QUIT')
        return ok and wait(lambda: 'state=idle' in cmd('emud.sock', 'STATUS'))
    # Nintendo DS (nightly 3): the old core's <rom>.sav becomes RetroArch's
    # <rom>.srm once; an existing .srm is never replaced, the .sav stays.
    nds = [l for l in cmd('libraryd.sock', 'GAMES\tsystem:nds').splitlines() if l.startswith('game=')][0].split('=')[1].split('\t')[0]
    ndsdir = '%s/users/%s/saves/nds' % (ud, user)
    os.makedirs(ndsdir, exist_ok=True)
    open(ndsdir + '/Kart.sav', 'wb').write(b'\x5a' * 512)
    def nds_session():
        ok = cmd('emud.sock', 'LAUNCH\t' + nds).startswith('OK')
        ok = ok and wait(lambda: 'state=running' in cmd('emud.sock', 'STATUS'))
        cmd('emud.sock', 'QUIT')
        return ok and wait(lambda: 'state=idle' in cmd('emud.sock', 'STATUS'))
    check('nds .sav copied to .srm', nds_session() and open(ndsdir + '/Kart.srm', 'rb').read() == b'\x5a' * 512
          and os.path.exists(ndsdir + '/Kart.sav'))
    open(ndsdir + '/Kart.srm', 'wb').write(b'\x01' * 512)
    check('nds .srm kept', nds_session() and open(ndsdir + '/Kart.srm', 'rb').read() == b'\x01' * 512)
    check('zx kempston on port 1', zx_session() and 'input_libretro_device_p1 = "513"' in open(fcfg).read())
    open(fcfg, 'w').write('input_libretro_device_p1 = "769"\n')
    check('zx user device kept', zx_session() and 'input_libretro_device_p1 = "769"' in open(fcfg).read()
          and '513' not in open(fcfg).read())
    cmd('emud.sock', 'GAME_RESET\t' + psx)
    open(t + '/hdmi-enabled', 'w').write('disabled\n')

    # Frameskip (GitHub #23): Off / Auto / Max per game and per system,
    # written for the session only; the user's core options come back.
    def psx_frameskip():
        ok = cmd('emud.sock', 'LAUNCH\t' + psx).startswith('OK')
        ok = ok and wait(lambda: 'state=running' in cmd('emud.sock', 'STATUS'))
        opts = dict(l.split(' = ', 1) for l in open(copts).read().splitlines() if ' = ' in l)
        cmd('emud.sock', 'QUIT')
        ok = ok and wait(lambda: 'state=idle' in cmd('emud.sock', 'STATUS'))
        return ok and (opts.get('pcsx_rearmed_frameskip_type'), opts.get('pcsx_rearmed_frameskip_interval'))
    check('frameskip not for snes', 'frameskip_supported=0\n' in cmd('emud.sock', 'GAME_SETTINGS\t%s\tsnes' % game))
    check('frameskip psx default off', 'frameskip_supported=1\nframeskip=\nframeskip_default=off\n'
          in cmd('emud.sock', 'GAME_SETTINGS\t%s\tpsx' % psx))
    check('reject bad frameskip', cmd('emud.sock', 'GAME_SET\t%s\tpsx\tframeskip\t5' % psx).startswith('ERR'))
    check('no frameskip choice keeps the user options', psx_frameskip() == (None, None))
    cmd('emud.sock', 'GAME_SET\t%s\tpsx\tframeskip\tmax' % psx)
    check('frameskip max in the session', psx_frameskip() == ('"auto"', '"3"'))
    check('frameskip user options restored', 'pcsx_rearmed_frameskip_type = "disabled"' in open(copts).read()
          and 'frameskip_default=off\n' in cmd('emud.sock', 'GAME_SETTINGS\t%s\tpsx' % psx))
    cmd('emud.sock', 'GAME_SET\t%s\tpsx\tframeskip\tauto' % psx)
    check('frameskip auto in the session', psx_frameskip() == ('"auto"', '"1"'))
    cmd('emud.sock', 'GAME_RESET\t' + psx)
    cmd('emud.sock', 'SYSTEM_SET\tpsx\tframeskip\tmax')
    check('frameskip follows the system', 'system_frameskip=max\n' in cmd('emud.sock', 'GAME_SETTINGS\t%s\tpsx' % psx)
          and psx_frameskip() == ('"auto"', '"3"'))
    cmd('emud.sock', 'SYSTEM_RESET\tpsx')

    # NES region: a PAL-only dump runs as PAL for the session when the
    # user's FCEUmm region is Auto; another game and a chosen region stay.
    nes = dict((l.split('\t')[2], l.split('=')[1].split('\t')[0])
               for l in cmd('libraryd.sock', 'GAMES\tsystem:nes').splitlines() if l.startswith('game='))
    def nes_region(name):
        ok = cmd('emud.sock', 'LAUNCH\t' + nes[name]).startswith('OK')
        ok = ok and wait(lambda: 'state=running' in cmd('emud.sock', 'STATUS'))
        opts = dict(l.split(' = ', 1) for l in open(copts).read().splitlines() if ' = ' in l)
        cmd('emud.sock', 'QUIT')
        ok = ok and wait(lambda: 'state=idle' in cmd('emud.sock', 'STATUS'))
        return ok and opts.get('fceumm_region')
    check('nes pal dump runs as PAL', nes_region('Pal') == '"PAL"')
    check('nes region Auto restored', 'fceumm_region = "Auto"\n' in open(copts).read())
    check('nes other dump stays Auto', nes_region('Ntsc') == '"Auto"')
    opts = open(copts).read().replace('fceumm_region = "Auto"', 'fceumm_region = "NTSC"')
    open(copts, 'w').write(opts)
    check('nes chosen region kept', nes_region('Pal') == '"NTSC"')
    open(copts, 'w').write(opts.replace('fceumm_region = "NTSC"', 'fceumm_region = "Auto"'))

    # Flycast accuracy (Beacon, 2026-12-07): Accurate = per-triangle sorting
    # and accurate shadows, Fast = per strip and none, for the session only;
    # no choice leaves the user's options alone.
    dc = [l for l in cmd('libraryd.sock', 'GAMES\tsystem:dreamcast').splitlines() if l.startswith('game=')][0].split('=')[1].split('\t')[0]
    def dc_session():
        ok = cmd('emud.sock', 'LAUNCH\t' + dc).startswith('OK')
        ok = ok and wait(lambda: 'state=running' in cmd('emud.sock', 'STATUS'))
        o = dict(l.split(' = ', 1) for l in open(copts).read().splitlines() if ' = ' in l)
        cmd('emud.sock', 'QUIT')
        ok = ok and wait(lambda: 'state=idle' in cmd('emud.sock', 'STATUS'))
        return ok and (o.get('reicast_alpha_sorting'), o.get('reicast_accurate_shadows'))
    check('flycast no choice keeps the user options', dc_session() == (None, None))
    cmd('emud.sock', 'GAME_SET\t%s\tdreamcast\taccuracy\taccurate' % dc)
    check('flycast accurate: per triangle and shadows', dc_session() == ('"per-triangle (normal)"', '"enabled"'))
    check('flycast user options restored', 'reicast_accurate_shadows = "disabled"\n' in open(copts).read()
          and 'reicast_alpha_sorting = "per-strip (fast, least accurate)"\n' in open(copts).read())
    cmd('emud.sock', 'GAME_SET\t%s\tdreamcast\taccuracy\tfast' % dc)
    check('flycast fast: per strip, no shadows', dc_session() == ('"per-strip (fast, least accurate)"', '"disabled"'))
    cmd('emud.sock', 'GAME_RESET\t' + dc)

    # Platform by the BIOS present (QA 2026-11-30): Amiga model/Kickstart
    # and Geolith AES/MVS for the session only; a user's choice stays.
    games = dict((l.split('\t')[2], l.split('=')[1].split('\t')[0])
                 for sysname in ('amiga', 'geolith')
                 for l in cmd('libraryd.sock', 'GAMES\tsystem:' + sysname).splitlines() if l.startswith('game='))
    def session_opts(name, keys):
        ok = cmd('emud.sock', 'LAUNCH\t' + games[name]).startswith('OK')
        ok = ok and wait(lambda: 'state=running' in cmd('emud.sock', 'STATUS'))
        opts = dict(l.split(' = ', 1) for l in open(copts).read().splitlines() if ' = ' in l)
        cmd('emud.sock', 'QUIT')
        ok = ok and wait(lambda: 'state=idle' in cmd('emud.sock', 'STATUS'))
        return ok and tuple(opts.get(k) for k in keys)
    bios = ud + '/bios/'
    amiga = ('puae_model_fd', 'puae_model_hd', 'puae_kickstart')
    check('amiga no kickstart: AROS', session_opts('Disk', amiga) == ('"A500"', None, '"aros"'))
    check('amiga options restored', 'puae_kickstart = "auto"\n' in open(copts).read())
    open(bios + 'kick40068.A1200', 'w').write('k')
    check('amiga only KS 3.1: floppy on A1200', session_opts('Disk', amiga) == ('"A1200"', None, '"auto"'))
    check('amiga only KS 3.1: hard disk as is', session_opts('Whd', amiga) == ('"A500"', '"A1200"', '"auto"'))
    open(bios + 'amiga-os-204.rom', 'w').write('k')
    check('amiga KS 2.04 (Amiga Forever name) before 3.1', session_opts('Disk', amiga)[0] == '"A500PLUS"')
    os.remove(bios + 'kick40068.A1200')
    check('amiga hard disk without KS 3.1: AROS', session_opts('Whd', amiga) == ('"A500"', '"A1200"', '"aros"'))
    open(bios + 'kick34005.A500', 'w').write('k')
    check('amiga KS 1.3 present: untouched', session_opts('Disk', amiga) == ('"A500"', '"A1200"', '"auto"'))
    os.remove(bios + 'kick34005.A500')
    opts = open(copts).read()
    open(copts, 'w').write(opts.replace('puae_model = "auto"', 'puae_model = "A600"'))
    check('amiga chosen model kept', session_opts('Disk', amiga) == ('"A500"', '"A1200"', '"auto"'))
    open(copts, 'w').write(opts)
    os.remove(bios + 'amiga-os-204.rom')
    neo = ('geolith_system_type',)
    check('geolith no BIOS: AES as is', session_opts('Neo', neo) == ('"aes"',))
    open(bios + 'neogeo.zip', 'w').write('z')
    check('geolith only neogeo.zip: MVS', session_opts('Neo', neo) == ('"mvs"',))
    check('geolith option restored', 'geolith_system_type = "aes"\n' in open(copts).read())
    opts = open(copts).read()
    open(copts, 'w').write(opts.replace('geolith_system_type = "aes"', 'geolith_system_type = "uni"'))
    check('geolith Universe BIOS kept', session_opts('Neo', neo) == ('"uni"',))
    open(copts, 'w').write(opts.replace('geolith_system_type = "aes"', 'geolith_system_type = "mvs"'))
    os.remove(bios + 'neogeo.zip')
    open(bios + 'aes.zip', 'w').write('z')
    check('geolith MVS chosen, only aes.zip: AES', session_opts('Neo', neo) == ('"aes"',))
    open(bios + 'neogeo.zip', 'w').write('z')
    check('geolith both BIOS: the choice stays', session_opts('Neo', neo) == ('"mvs"',))
    open(copts, 'w').write(opts)
    for f in ('aes.zip', 'neogeo.zip'):
        os.remove(bios + f)

    # System Settings (GitHub #12): a game's unset key follows its system.
    sysdir = '%s/users/%s/appdata/nuubos-emulation/systems' % (ud, user)
    ss = cmd('emud.sock', 'SYSTEM_SETTINGS\tpsx')
    check('system defaults', 'core=pcsx_rearmed\n' in ss and 'resolution=\n' in ss and 'games=0\n' in ss)
    check('system rejects bad value', cmd('emud.sock', 'SYSTEM_SET\tpsx\tresolution\t4x').startswith('ERR'))
    check('system rejects bad name', cmd('emud.sock', 'SYSTEM_SETTINGS\t../x').startswith('ERR'))
    check('system set', cmd('emud.sock', 'SYSTEM_SET\tpsx\tresolution\t2x').startswith('OK')
          and cmd('emud.sock', 'SYSTEM_SET\tpsx\taspect\t16:9').startswith('OK')
          and open(sysdir + '/psx.conf').read() == 'aspect=16:9\nresolution=2x\n')
    gs = cmd('emud.sock', 'GAME_SETTINGS\t%s\tpsx' % psx)
    check('game lists its system values', 'resolution=\n' in gs and 'system_resolution=2x\n' in gs
          and 'system_aspect=16:9\n' in gs and 'aspect=\n' in gs)
    check('game follows its system', psx_session(False) == 'enabled'
          and 'aspect_ratio_index = "1"' in open(t + '/last-session.cfg').read())
    cmd('emud.sock', 'GAME_SET\t%s\tpsx\tresolution\t1x' % psx)
    check('game choice wins over the system', psx_session(False) == 'disabled')
    check('system counts the games with their own', 'games=1\n' in cmd('emud.sock', 'SYSTEM_SETTINGS\tpsx'))
    psx_session(False)
    two = 'video_max_swapchain_images = "2"' in open(t + '/last-session.cfg').read()
    own = '%s/users/%s/appdata/nuubos-emulation/games/%s.conf' % (ud, user, psx)
    kept = open(own).read()
    open(own, 'a').write('cpu_step=2\n')
    psx_session(False)
    open(own, 'w').write(kept)
    check('a game that needs the full clock: three images, else two', two
          and 'video_max_swapchain_images = "3"' in open(t + '/last-session.cfg').read())
    open('%s/users/%s/appdata/nuubos-emulation/games/%s.conf' % (ud, user, psx), 'a').write('nds_layout=hybrid\n')
    check('system resets its games', cmd('emud.sock', 'SYSTEM_RESET_GAMES\tpsx') == 'OK 1\n'
          and 'games=0\n' in cmd('emud.sock', 'SYSTEM_SETTINGS\tpsx')
          and open('%s/users/%s/appdata/nuubos-emulation/games/%s.conf' % (ud, user, psx)).read() == 'nds_layout=hybrid\n')
    snes_ss = cmd('emud.sock', 'SYSTEM_SET\tsnes\tcore\tbsnes')
    check('system emulator is the game default', snes_ss.startswith('OK')
          and 'core_default=bsnes\n' in cmd('emud.sock', 'GAME_SETTINGS\t%s\tsnes' % game))
    check('other system untouched', 'system_core=\n' in cmd('emud.sock', 'GAME_SETTINGS\t%s\tn64' % game))
    open(sysdir + '/n64.conf', 'w').write('core=parallel_n64_nuubos\n')
    check('old core id read as its new one', 'system_core=parallel_n64\n' in cmd('emud.sock', 'GAME_SETTINGS\t%s\tn64' % game))
    os.remove(sysdir + '/n64.conf')
    check('system reset', cmd('emud.sock', 'SYSTEM_RESET\tpsx').startswith('OK')
          and cmd('emud.sock', 'SYSTEM_RESET\tsnes').startswith('OK') and os.listdir(sysdir) == [])
    cmd('emud.sock', 'GAME_RESET\t' + psx)
    open(t + '/hdmi-enabled', 'w').write('disabled\n')

    # Controls (user request 2026-10-29): per system, per game, sent to
    # inputd as REMAP after the hotkeys.
    input_lines = []
    isrv = socket.socket(socket.AF_UNIX)
    isrv.bind(run + '/inputd.sock')
    isrv.listen(8)
    def input_conn(conn):
        f = conn.makefile('rw')
        for line in f:
            input_lines.append(line.strip())
            if line.startswith('GAMEPADS ON') or line.startswith('SCREENSHOTS OWN'):
                f.write('OK\n'); f.flush()
            elif line.startswith('BIND GET'):
                f.write('304\n'); f.flush()
    def fake_inputd():
        while True:
            try:
                conn, _ = isrv.accept()
            except OSError:
                return
            threading.Thread(target=input_conn, args=(conn,), daemon=True).start()
    threading.Thread(target=fake_inputd, daemon=True).start()
    def remap_sent():
        del input_lines[:]
        psx_session(False)
        return [l for l in input_lines if l.startswith('REMAP')]
    gs = cmd('emud.sock', 'GAME_SETTINGS\t%s\tpsx' % psx)
    check('controls: system pad listed', 'pad=menu_confirm:#1459,menu_back:#1460,' in gs and 'remap=\n' in gs)
    check('controls: generic pad', 'pad=menu_back:A,menu_confirm:B,face_north:X,' in cmd('emud.sock', 'SYSTEM_SETTINGS\tcps2'))
    # arqN64 maps the C buttons its own way (EMU-12): the page follows the emulator.
    conf = open(emu_share + '/cores.conf').read()
    open(emu_share + '/cores.conf', 'w').write(conf.replace('n64|parallel_n64', 'n64|parallel_n64,arq_n64'))
    open(cores + '/arq_n64_libretro.so', 'w').write('')
    pad = lambda: re.search('^pad=(.*)$', cmd('emud.sock', 'SYSTEM_SETTINGS\tn64'), re.M)[1]
    was = pad()
    cmd('emud.sock', 'SYSTEM_SET\tn64\tcore\tarq_n64')
    check('controls: the pad of the emulator chosen', 'l1:C \u2190' in was and 'l1:L,r1:R' in pad())
    cmd('emud.sock', 'SYSTEM_SET\tn64\tcore\t')
    os.unlink(cores + '/arq_n64_libretro.so')
    open(emu_share + '/cores.conf', 'w').write(conf)
    check('controls: none by default', remap_sent() == ['REMAP'])
    check('controls: bad values refused', cmd('emud.sock', 'SYSTEM_SET\tpsx\tremap_l1\tquick_menu').startswith('ERR')
          and cmd('emud.sock', 'SYSTEM_SET\tpsx\tremap_x\tl1').startswith('ERR'))
    check('controls: system set', cmd('emud.sock', 'SYSTEM_SET\tpsx\tremap_face_west\tmenu_confirm').startswith('OK')
          and cmd('emud.sock', 'SYSTEM_SET\tpsx\tremap_l3\tnone').startswith('OK')
          and open(sysdir + '/psx.conf').read() == 'remap_face_west=menu_confirm\nremap_l3=none\n')
    gs = cmd('emud.sock', 'GAME_SETTINGS\t%s\tpsx' % psx)
    check('controls: game lists the system', 'system_remap=face_west:menu_confirm,l3:none\n' in gs and 'remap=\n' in gs)
    check('controls: game follows its system', remap_sent() == ['REMAP face_west:menu_confirm,l3:none'])
    cmd('emud.sock', 'GAME_SET\t%s\tpsx\tremap_face_west\tface_west' % psx)
    cmd('emud.sock', 'GAME_SET\t%s\tpsx\tremap_face_north\tmenu_back' % psx)
    check('controls: game wins', remap_sent() == ['REMAP face_north:menu_back,face_west:face_west,l3:none'])
    check('controls: system counts the game', 'games=1\n' in cmd('emud.sock', 'SYSTEM_SETTINGS\tpsx'))
    check('controls: reset all', cmd('emud.sock', 'GAME_SET\t%s\tpsx\tremap\t' % psx).startswith('OK')
          and remap_sent() == ['REMAP face_west:menu_confirm,l3:none'])
    cmd('emud.sock', 'SYSTEM_RESET\tpsx')
    isrv.close()
    os.unlink(run + '/inputd.sock')

    check('reset', cmd('emud.sock', 'GAME_RESET\t' + game).startswith('OK'))
    check('reset removes file', not os.path.exists('%s/users/%s/appdata/nuubos-emulation/games/%s.conf' % (ud, user, game)))
    check('inherited again', 'core=snes9x\n' in cmd('emud.sock', 'GAME_SETTINGS\t%s\tsnes' % game))

    # User emulation settings.
    st0 = cmd('emud.sock', 'SETTINGS')
    check('settings defaults', 'slots=10\n' in st0 and 'slot_rotation=1\n' in st0 and 'crt=0\n' in st0
          and 'save_sort=system\n' in st0 and 'state_sort=system\n' in st0
          and 'hotkey_save_state=r1\n' in st0 and 'hotkey_quit=settings\n' in st0
          and 'position=center\n' in st0)
    check('reject position', cmd('emud.sock', 'SET\tposition\tleft').startswith('ERR'))
    check('reject slots', cmd('emud.sock', 'SET\tslots\t0').startswith('ERR'))
    check('reject hotkey', cmd('emud.sock', 'SET\thotkey_quit\tquick_menu').startswith('ERR'))
    check('reject overlay item', cmd('emud.sock', 'SET\toverlay_items\tfps,disk').startswith('ERR'))
    check('set slots', cmd('emud.sock', 'SET\tslots\t3').startswith('OK'))
    check('set hotkey', cmd('emud.sock', 'SET\thotkey_quit\tl3').startswith('OK'))
    check('settings stored', 'hotkey_quit=l3\n' in cmd('emud.sock', 'SETTINGS'))
    # Only important notifications in games (user decision 2026-12-13): off by default.
    check('quiet notifications off by default', 'quiet_notifications=0\n' in st0)
    check('reject quiet notifications', cmd('emud.sock', 'SET\tquiet_notifications\tyes').startswith('ERR'))
    check('set quiet notifications', cmd('emud.sock', 'SET\tquiet_notifications\t1').startswith('OK')
          and 'quiet_notifications=1\n' in cmd('emud.sock', 'SETTINGS'))
    check('quiet notifications not in an idle snapshot', 'quiet_notifications=0\n' in cmd('emud.sock', 'STATUS'))
    # CRT Effect off by default (user decision 2026-12-13, #41).
    check('sharp filter by default', 'filter_default=sharp\n' in cmd('emud.sock', 'GAME_SETTINGS\t%s\tsnes' % game))
    check('set crt on', cmd('emud.sock', 'SET\tcrt\t1').startswith('OK'))
    check('crt filter default', 'filter_default=crt\n' in cmd('emud.sock', 'GAME_SETTINGS\t%s\tsnes' % game))
    check('set crt off', cmd('emud.sock', 'SET\tcrt\t0').startswith('OK'))
    check('sharp filter default', 'filter_default=sharp\n' in cmd('emud.sock', 'GAME_SETTINGS\t%s\tsnes' % game))

    # Pixel perfect, start from the beginning, rotation.
    def launch(mode=''):
        for f in ('/args', '/last-session.cfg'):
            if os.path.exists(t + f): os.remove(t + f)
        ok = cmd('emud.sock', 'LAUNCH\t' + game + ('\t' + mode if mode else '')).startswith('OK')
        return ok and wait(lambda: os.path.exists(t + '/last-session.cfg') and os.path.exists(t + '/args'))
    def session():
        return open(t + '/last-session.cfg').read()
    def args():
        return open(t + '/args').read()
    def idle_state():
        return wait(lambda: 'state_busy=0' in cmd('emud.sock', 'STATUS'))
    sdir = '%s/users/%s/states/snes/' % (ud, user)
    # Start from no states.
    for f in os.listdir(sdir): os.remove(sdir + f)
    # Bezels are on by default (2026-10-15); the presentation checks below
    # are the plain picture.
    check('bezels off', cmd('emud.sock', 'SET\tbezels\t0').startswith('OK'))
    check('launch new', launch('new'))
    check('panel renders native', wait(lambda: open(t + '/render-height').read() == '\n'))
    sess = session()
    # Nightly 3: the default fills the screen (aspect kept), Smart is a choice.
    check('fits the screen, centred', 'aspect_ratio_index = "22"' in sess and 'video_scale_integer = "false"' in sess
          and 'video_viewport_bias_y = "0.500000"' in sess and 'video_shader_enable = "true"' in sess
          and open(t + '/pixel-crop').read() == '\n')
    # Slot rotation (default): emud saves the next slot at quit, not RetroArch.
    check('no auto save with rotation, no auto load', 'savestate_auto_save = "false"' in sess and 'savestate_auto_load = "false"' in sess)
    check('RetroArch notifications off', 'notification_show_save_state = "false"' in sess
          and 'notification_show_screenshot_flash = "2"' in sess and 'menu_show_load_content_animation = "false"' in sess)
    check('no entry slot, sharp shader', '--entryslot' not in args()
          and '--set-shader %s/shaders/global.slangp -L' % emu_share in args()
          and 'video_driver = "vulkan"' in sess)
    # Input latency, Vulkan (2026-12-22): two swap chain images except on
    # GPU-heavy cores (Flycast, PPSSPP: four).
    check('vulkan swap chain of two images', 'video_max_swapchain_images = "2"' in sess)
    slots = []
    for _ in range(4):
        check('save', cmd('emud.sock', 'SAVE_STATE').startswith('OK'))
        idle_state()
        slots.append([l for l in cmd('emud.sock', 'STATUS').splitlines() if l.startswith('slot=')][0])
    check('rotation wraps', slots == ['slot=0', 'slot=1', 'slot=2', 'slot=0'])
    sts = cmd('emud.sock', 'STATES')
    check('states listed', 'slots=3\n' in sts and all('state=%d\t' % n in sts for n in (0, 1, 2)))
    # DELETE_STATE (X in the state lists): a state of the running game.
    open(sdir + 'Mario.state9', 'w').write('x')
    check('delete a state of the running game', cmd('emud.sock', 'DELETE_STATE\t9').startswith('OK')
          and not os.path.exists(sdir + 'Mario.state9'))
    check('delete a missing state', cmd('emud.sock', 'DELETE_STATE\t9').startswith('ERR none'))
    check('delete: bad slot', all(cmd('emud.sock', 'DELETE_STATE\t' + v).startswith('ERR slot')
                                  for v in ('x', '-2', '99', '1x', '')))
    before = os.path.getmtime(sdir + 'Mario.state1')
    seen = len(notes)
    time.sleep(1.1)  # resume compares state mtimes in seconds
    check('quit accepted', cmd('emud.sock', 'QUIT').startswith('OK'))
    check('idle', wait(lambda: 'state=idle' in cmd('emud.sock', 'STATUS')))
    check('quit saved the next slot', os.path.getmtime(sdir + 'Mario.state1') > before
          and not os.path.exists(sdir + 'Mario.state.auto'))
    check('quit save quiet', not any('game.state.saved' in n for n in notes[seen:]))
    check('vulkan swap chain depth not left in retroarch.cfg',
          'video_max_swapchain_images = "2"' not in open(radir + '/retroarch.cfg').read())

    # Sleep with rotation: the next slot, the game keeps running.
    check('launch resume', launch())
    check('resume from the quit slot', '--entryslot 1 ' in args())
    before = os.path.getmtime(sdir + 'Mario.state2')
    time.sleep(1.1)
    check('pre-power sleep', cmd('emud.sock', 'PRE_POWER\tsleep').startswith('OK'))
    check('sleep saved the next slot', os.path.getmtime(sdir + 'Mario.state2') > before
          and 'state=running' in cmd('emud.sock', 'STATUS'))
    # RetroArch says it once when a save cannot be written (patch 0021).
    check('no warning while saves work', not any('game.no_saving' in n for n in notes))
    open(t + '/save-fails', 'w').close()
    cmd('emud.sock', 'SAVE_STATE')
    check('a save that fails is told', wait(lambda: sum('game.no_saving' in n for n in notes) == 1))
    os.remove(t + '/save-fails')
    idle_state()
    cmd('emud.sock', 'QUIT'); wait(lambda: 'state=idle' in cmd('emud.sock', 'STATUS'))
    # A card full or read-only: told when the game starts, which starts.
    open(t + '/card-full', 'w').close()
    check('starts with a full card', launch())
    check('a full card is told at the start', wait(lambda: sum('game.no_saving' in n for n in notes) == 2))
    os.remove(t + '/card-full')
    cmd('emud.sock', 'QUIT'); wait(lambda: 'state=idle' in cmd('emud.sock', 'STATUS'))

    # Menu on Sleep (nightly 4): PRE_POWER sleep asks inputd to show the
    # Quick Menu, only with the setting on.
    sleep_lines = []
    isrv = socket.socket(socket.AF_UNIX)
    isrv.bind(run + '/inputd.sock')
    isrv.listen(8)
    def sleep_conn(conn):
        f = conn.makefile('rw')
        for line in f:
            sleep_lines.append(line.strip())
            if line.startswith(('GAMEPADS ON', 'SCREENSHOTS OWN', 'MENU SHOW', 'HOTKEYS')):
                f.write('OK\n'); f.flush()
    def sleep_inputd():
        while True:
            try:
                conn, _ = isrv.accept()
            except OSError:
                return
            threading.Thread(target=sleep_conn, args=(conn,), daemon=True).start()
    threading.Thread(target=sleep_inputd, daemon=True).start()
    # A hotkey can be off (TraceFractal, 2026-12-31), on Home too.
    hk = lambda: [l for l in sleep_lines if l.startswith('HOTKEYS')]
    check('hotkey off', cmd('emud.sock', 'SET\thotkey_screenshot\toff').startswith('OK')
          and 'hotkey_screenshot=off\n' in cmd('emud.sock', 'SETTINGS'))
    check('hotkey off sent for Home', wait(lambda: hk() and ' screenshot=off' in hk()[-1]))
    check('hotkey: bad value refused', cmd('emud.sock', 'SET\thotkey_screenshot\tnone').startswith('ERR'))
    del sleep_lines[:]
    os.rename(run + '/user/active', run + '/user/away'); os.rename(run + '/user/away', run + '/user/active')
    check('hotkeys sent when a user enters', wait(lambda: hk() and ' screenshot=off' in hk()[-1]))
    cmd('emud.sock', 'SET\thotkey_screenshot\tl2')
    check('menu on sleep off by default', 'menu_on_sleep=0\n' in cmd('emud.sock', 'SETTINGS'))
    check('menu on sleep: launch', launch())
    cmd('emud.sock', 'PRE_POWER\tsleep')
    check('menu on sleep off: no Quick Menu', 'MENU SHOW' not in sleep_lines)
    check('menu on sleep: set', cmd('emud.sock', 'SET\tmenu_on_sleep\t1').startswith('OK')
          and 'menu_on_sleep=1\n' in cmd('emud.sock', 'SETTINGS'))
    check('menu on sleep: bad value refused', cmd('emud.sock', 'SET\tmenu_on_sleep\tyes').startswith('ERR'))
    # The sleep waits until the menu is on the screen, a second at most.
    shown = run + '/quick-menu-mapped'
    late = threading.Timer(0.5, lambda: open(shown, 'w').close())
    late.start(); began = time.monotonic()
    ok = cmd('emud.sock', 'PRE_POWER\tsleep').startswith('OK')
    check('menu on sleep: the sleep waits for the Quick Menu', ok and 'MENU SHOW' in sleep_lines
          and 0.45 < time.monotonic() - began < 0.9)
    began = time.monotonic(); cmd('emud.sock', 'PRE_POWER\tsleep')
    check('menu on sleep: no wait when it is open', time.monotonic() - began < 0.45)
    os.remove(shown)
    began = time.monotonic(); ok = cmd('emud.sock', 'PRE_POWER\tsleep').startswith('OK')
    check('menu on sleep: a menu that never comes does not stop the sleep', ok and 0.9 < time.monotonic() - began < 2)
    del sleep_lines[:]
    check('menu on sleep: not before a restart', cmd('emud.sock', 'PRE_POWER\trestart').startswith('OK')
          and 'MENU SHOW' not in sleep_lines)
    wait(lambda: 'state=idle' in cmd('emud.sock', 'STATUS'))
    cmd('emud.sock', 'SET\tmenu_on_sleep\t0')
    # Continue Last Game at Start: only a Power Off, only when asked for, once.
    last, ask = t + '/last-game', lambda: cmd('emud.sock', 'LAST_GAME').strip()
    def off(action):
        ok = launch() and cmd('emud.sock', 'PRE_POWER\t' + action).startswith('OK')
        return ok and wait(lambda: 'state=idle' in cmd('emud.sock', 'STATUS'))
    check('last game: off by default', 'resume_at_start=0\n' in cmd('emud.sock', 'SETTINGS'))
    check('last game: off, nothing kept', off('poweroff') and not os.path.exists(last) and ask() == 'ERR none')
    check('last game: set', cmd('emud.sock', 'SET\tresume_at_start\t1').startswith('OK'))
    check('last game: not after a restart', off('restart') and ask() == 'ERR none')
    check('last game: kept at Power Off', off('poweroff') and open(last).read() == '%s\t%s\n' % (user, game))
    os.rename(run + '/user/active', run + '/user/away')
    check('last game: waits for the user picker', ask() == 'ERR wait' and os.path.exists(last))
    os.rename(run + '/user/away', run + '/user/active')
    check('last game: given out', ask() == 'OK ' + game)
    check('last game: once', ask() == 'ERR none' and not os.path.exists(last))
    open(last, 'w').write('bbbbbbbb-bbbb-bbbb-bbbb-bbbbbbbbbbbb\t%s\n' % game)
    check('last game: another user has none, nor keeps it', ask() == 'ERR none' and not os.path.exists(last))
    check('last game: Power Off from Home forgets the old one', off('poweroff') and os.path.exists(last)
          and cmd('emud.sock', 'PRE_POWER\tpoweroff').startswith('OK') and not os.path.exists(last))
    off('poweroff'); cmd('emud.sock', 'SET\tresume_at_start\t0')
    check('last game: turned off meanwhile', ask() == 'ERR none')
    isrv.close()
    os.unlink(run + '/inputd.sock')

    # Without rotation RetroArch keeps the automatic state.
    check('rotation off', cmd('emud.sock', 'SET\tslot_rotation\t0').startswith('OK'))
    check('launch, rotation off', launch())
    check('auto save without rotation', 'savestate_auto_save = "true"' in session())
    check('save state pictures on', 'savestate_thumbnail_enable = "true"' in session())
    cmd('emud.sock', 'QUIT'); wait(lambda: 'state=idle' in cmd('emud.sock', 'STATUS'))
    check('auto state written', os.path.exists(sdir + 'Mario.state.auto'))
    check('states by game', 'state=-1\t' in cmd('emud.sock', 'STATES\t' + game))
    # DELETE_STATE by game before it starts (Home's Start Game page); the
    # state's picture is listed and goes with it.
    open(sdir + 'Mario.state.png', 'w').write('png')
    check('STATES lists the picture', ('state=0\t' in cmd('emud.sock', 'STATES\t' + game))
          and ('\t' + sdir + 'Mario.state.png\n') in cmd('emud.sock', 'STATES\t' + game))
    # Where its files are, for nuubos-syncd's GAME (2027-01-01).
    check('SAVE_FILES', cmd('emud.sock', 'SAVE_FILES\t' + game) ==
          'OK %s/users/%s/saves/snes/Mario\t%sMario\n' % (ud, user, sdir))
    check('SAVE_FILES needs a game', cmd('emud.sock', 'SAVE_FILES').startswith('ERR game')
          and cmd('emud.sock', 'SAVE_FILES\tnope').startswith('ERR game'))
    check('delete needs a session or a game', cmd('emud.sock', 'DELETE_STATE\t0').startswith('ERR no-session'))
    check('delete by game', cmd('emud.sock', 'DELETE_STATE\t0\t' + game).startswith('OK')
          and not os.path.exists(sdir + 'Mario.state') and not os.path.exists(sdir + 'Mario.state.png')
          and 'state=0\t' not in cmd('emud.sock', 'STATES\t' + game))
    check('delete by unknown game', cmd('emud.sock', 'DELETE_STATE\t0\tnope').startswith('ERR game'))
    # A state names the emulator that wrote it (RetroArch patch 0024,
    # 2027-01-01), plain or compressed: another emulator's is shown with its
    # name, left alone by Resume, and opens with that emulator.
    def ra_state(core, rzip=False):
        b = b'RASTATE\x01'
        if core:
            b += b'NCOR' + len(core).to_bytes(4, 'little') + core.encode().ljust((len(core) + 7) // 8 * 8, b'\0')
        b += b'MEM ' + (4096).to_bytes(4, 'little') + os.urandom(4096) + b'END \0\0\0\0'
        if not rzip: return b
        z = zlib.compress(b)
        return b'#RZIPv\x01#' + (1 << 17).to_bytes(4, 'little') + len(b).to_bytes(8, 'little') + len(z).to_bytes(4, 'little') + z
    def put(name, core, age=0, rzip=False, png=False):
        open(sdir + name, 'wb').write(ra_state(core, rzip))
        os.utime(sdir + name, (time.time() - age,) * 2)
        if png: open(sdir + name + '.png', 'w').write(core)
    def states():
        return {l.split('\t')[0][6:] + ('*' if l.count('\t') > 3 and ':' in l.split('\t')[5] else ''): l.split('\t')[3:]
                for l in cmd('emud.sock', 'STATES\t' + game).splitlines() if l.startswith('state=')}
    def core_used():
        return [l[5:] for l in cmd('emud.sock', 'STATUS').splitlines() if l.startswith('core=')][0]
    def stop():
        cmd('emud.sock', 'QUIT'); return wait(lambda: 'state=idle' in cmd('emud.sock', 'STATUS'))
    def clean():
        for f in os.listdir(sdir): os.remove(sdir + f)
    clean()
    put('Mario.state', 'snes9x', 300); put('Mario.state1', 'bsnes', 100, rzip=True)
    put('Mario.state2', None, 400)
    st = states()
    check('own and unnamed states without a name', len(st['0']) == 1 and len(st['2']) == 1)
    check('another emulator\'s state with its name', st['1'][1:] == ['bsnes', '1'])
    check('resume takes its own state, not the newest', launch() and args().count('--entryslot 0') == 1 and core_used() == 'snes9x')
    check('the core name goes to RetroArch', open(t + '/state-core').read().strip() == 'snes9x')
    cmd('emud.sock', 'SLOT\t1'); seen = len(notes)
    cmd('emud.sock', 'LOAD_STATE')
    check('another\'s state not loaded in a game', wait(lambda: any('game.state.failed' in n for n in notes[seen:]))
          and 'state_busy=0' in cmd('emud.sock', 'STATUS'))
    stop()
    check('its state starts the game with it', launch('slot:1') and core_used() == 'bsnes'
          and '--entryslot 1' in args() and open(t + '/launched-core').read().strip().endswith('bsnes_libretro.so'))
    stop()
    check('for that session only', launch('new') and core_used() == 'snes9x'); stop()
    clean(); put('Mario.state', 'bsnes', 50); put('Mario.state1', 'bsnes', 60)
    check('none of its own: from the beginning', launch() and '--entryslot' not in args()
          and 'savestate_auto_load = "false"' in session() and core_used() == 'snes9x')
    check('a save goes to a free slot', cmd('emud.sock', 'SAVE_STATE').startswith('OK') and idle_state()
          and os.path.exists(sdir + 'Mario.state2'))
    stop()
    clean(); put('Mario.state', 'notthere')
    check('an emulator not installed: shown, not startable', states()['0'][1:] == ['notthere', '0']
          and cmd('emud.sock', 'LAUNCH\t%s\tslot:0' % game).startswith('ERR state-core'))
    clean(); put('Mario.state', 'snes9x_nuubos')
    check('our build and the plain core are one emulator', len(states()['0']) == 1)
    # With rotation a save passes over the slots of another emulator.
    cmd('emud.sock', 'SET\tslot_rotation\t1')
    clean(); put('Mario.state', 'snes9x', 10); put('Mario.state1', 'bsnes', 20)
    check('rotation skips another\'s slot', launch() and cmd('emud.sock', 'SAVE_STATE').startswith('OK')
          and idle_state() and os.path.exists(sdir + 'Mario.state2')
          and open(sdir + 'Mario.state1', 'rb').read(7) == b'RASTATE')
    stop()
    cmd('emud.sock', 'SET\tslot_rotation\t0')
    # The automatic state of another emulator waits aside, and comes back.
    clean(); put('Mario.state.auto', 'bsnes', 30, png=True)
    check('another\'s automatic state listed', states()['-1'][1:] == ['bsnes', '-1'])
    check('not resumed', launch() and 'savestate_auto_load = "false"' in session()); stop()
    check('kept aside with its picture', open(sdir + 'Mario.state.auto.bsnes', 'rb').read(7) == b'RASTATE'
          and open(sdir + 'Mario.state.auto.bsnes.png').read() == 'bsnes'
          and open(sdir + 'Mario.state.auto', 'rb').read(7) != b'RASTATE')
    put('Mario.state.auto', 'snes9x')
    st = states()
    check('both automatic states listed', len(st['-1']) == 1 and st['-1*'][1:] == ['bsnes', '-1:bsnes'])
    check('the one aside starts its emulator', launch('slot:-1:bsnes') and core_used() == 'bsnes'
          and 'savestate_auto_load = "true"' in session()
          and os.path.exists(sdir + 'Mario.state.auto.snes9x') and not os.path.exists(sdir + 'Mario.state.auto.bsnes'))
    stop()
    put('Mario.state.auto', 'bsnes')
    check('and the other comes back', launch() and core_used() == 'snes9x' and 'savestate_auto_load = "true"' in session()
          and not os.path.exists(sdir + 'Mario.state.auto.snes9x')); stop()
    check('delete the one aside', cmd('emud.sock', 'DELETE_STATE\t-1:bsnes\t' + game).startswith('OK')
          and not os.path.exists(sdir + 'Mario.state.auto.bsnes'))
    check('bad ids refused', cmd('emud.sock', 'DELETE_STATE\t-1:../x\t' + game).startswith('ERR slot')
          and cmd('emud.sock', 'LAUNCH\t%s\tslot:-1:../x' % game).startswith('ERR state'))
    clean(); put('Mario.state.auto', None); put('Mario.state1', None, 50); put('Mario.state2', None, 40)
    check('launch resume auto', launch())
    check('resume from auto', 'savestate_auto_load = "true"' in session() and '--entryslot' not in args())
    cmd('emud.sock', 'QUIT'); wait(lambda: 'state=idle' in cmd('emud.sock', 'STATUS'))
    cmd('emud.sock', 'SET\tslot_rotation\t1')
    future = time.time() + 100
    os.utime(sdir + 'Mario.state1', (future, future))
    check('launch resume slot', launch())
    check('resume from slot', '--entryslot 1 ' in args() and 'savestate_auto_load = "false"' in session()
          and 'slot=1\n' in cmd('emud.sock', 'STATUS'))
    cmd('emud.sock', 'QUIT'); wait(lambda: 'state=idle' in cmd('emud.sock', 'STATUS'))
    # The game's own save newer than its last state (played on with another
    # emulator, or hardcore): Resume does not go back (TraceFractal).
    sv = '%s/users/%s/saves/snes/' % (ud, user)
    for name, age, loaded in (('Mario.srm', 400, False), ('Mario.srm', 60, True), ('Mario.rtc', 400, True),
                             ('Mario 2.srm', 400, True), ('Mario.srm', -400, True)):
        os.makedirs(sv, exist_ok=True)
        open(sv + name, 'w').write('x')
        newest = max(os.path.getmtime(sdir + x) for x in os.listdir(sdir) if x.startswith('Mario.state'))
        os.utime(sv + name, (newest + age, newest + age))
        launch()
        check('resume with %s %+d s' % (name, age), ('--entryslot' in args()) == loaded)
        cmd('emud.sock', 'QUIT'); wait(lambda: 'state=idle' in cmd('emud.sock', 'STATUS'))
        os.remove(sv + name)
    check('reject missing state', cmd('emud.sock', 'LAUNCH\t%s\tslot:-2' % game).startswith('ERR'))

    # Automatic Save off (Discord 2026-12-30), for a game and for a system:
    # no state at quit, sleep or restart; a plain start is from the beginning.
    idle = lambda: wait(lambda: 'state=idle' in cmd('emud.sock', 'STATUS'))
    kept = lambda: {f: os.path.getmtime(sdir + f) for f in os.listdir(sdir)}
    check('autosave: on by default', 'autosave_supported=1\nautosave=\n' in cmd('emud.sock', 'GAME_SETTINGS\t%s\tsnes' % game))
    check('autosave: bad value', cmd('emud.sock', 'GAME_SET\t%s\tsnes\tautosave\t0' % game).startswith('ERR'))
    for head in ('GAME_SET\t%s\tsnes' % game, 'SYSTEM_SET\tsnes'):
        who = head.split('_')[0].lower()
        check('autosave %s: off' % who, cmd('emud.sock', head + '\tautosave\toff').startswith('OK')
              and 'autosave=off\n' in cmd('emud.sock', 'GAME_SETTINGS\t%s\tsnes' % game))
        for rotation in ('1', '0'):
            cmd('emud.sock', 'SET\tslot_rotation\t' + rotation)
            before = kept()
            check('autosave %s: launch, rotation %s' % (who, rotation), launch())
            check('autosave %s: from the beginning' % who, '--entryslot' not in args()
                  and 'savestate_auto_load = "false"' in session() and 'savestate_auto_save = "false"' in session())
            check('autosave %s: the last own slot stays selected' % who, 'slot=1\n' in cmd('emud.sock', 'STATUS'))
            check('autosave %s: sleep saves nothing' % who, cmd('emud.sock', 'PRE_POWER\tsleep').startswith('OK') and kept() == before)
            cmd('emud.sock', 'QUIT'); idle()
            check('autosave %s: quit saves nothing' % who, kept() == before)
            launch()
            check('autosave %s: restart saves nothing' % who, cmd('emud.sock', 'PRE_POWER\trestart').startswith('OK') and kept() == before)
            idle()
        check('autosave %s: an own state still starts' % who, launch('slot:1') and '--entryslot 1 ' in args())
        cmd('emud.sock', 'QUIT'); idle()
        if who == 'system':
            check('autosave: a game stays on', cmd('emud.sock', 'GAME_SET\t%s\tsnes\tautosave\ton' % game).startswith('OK')
                  and 'autosave=on\n' in cmd('emud.sock', 'GAME_SETTINGS\t%s\tsnes' % game))
            launch()
            check('autosave: on for the game', 'savestate_auto_save = "true"' in session())
            cmd('emud.sock', 'QUIT'); idle()
            cmd('emud.sock', 'GAME_SET\t%s\tsnes\tautosave\t' % game)
        cmd('emud.sock', head + '\tautosave\t')
    cmd('emud.sock', 'SET\tslot_rotation\t1')
    future += 200
    os.utime(sdir + 'Mario.state1', (future, future))

    # Picture Position (GitHub #13) and per-game Square Pixels (#15).
    check('set position top', cmd('emud.sock', 'SET\tposition\ttop').startswith('OK'))
    launch('new')
    check('picture at the top', 'video_viewport_bias_y = "0.000000"' in session()
          and 'video_viewport_bias_portrait_y = "0.000000"' in session())
    cmd('emud.sock', 'QUIT'); wait(lambda: 'state=idle' in cmd('emud.sock', 'STATUS'))
    check('set position bottom', cmd('emud.sock', 'SET\tposition\tbottom').startswith('OK')
          and 'position=bottom\n' in cmd('emud.sock', 'SETTINGS'))
    check('set square pixels', cmd('emud.sock', 'GAME_SET\t%s\tsnes\taspect\tsquare' % game).startswith('OK'))
    launch('new')
    sess = session()
    check('square pixels', 'aspect_ratio_index = "21"' in sess and 'video_scale_integer = "true"' in sess
          and 'video_viewport_bias_y = "1.000000"' in sess and open(t + '/pixel-crop').read() == '8\n'
          and open(t + '/bezel').read() == '\n')
    cmd('emud.sock', 'QUIT'); wait(lambda: 'state=idle' in cmd('emud.sock', 'STATUS'))
    cmd('emud.sock', 'GAME_SET\t%s\tsnes\taspect\t' % game)
    # Scaling policy, independent of aspect (shape): combines freely
    # (2026-10-30), e.g. a shape ("4:3") was never expressible with true
    # Integer Scaling before this split, since "aspect" alone used to pick
    # both shape and policy as a single choice.
    check('set 4:3 + integer', cmd('emud.sock', 'GAME_SET\t%s\tsnes\taspect\t4:3' % game).startswith('OK')
          and cmd('emud.sock', 'GAME_SET\t%s\tsnes\tscaling\tinteger' % game).startswith('OK'))
    launch('new')
    check('4:3 shape with integer policy', 'aspect_ratio_index = "0"' in session()
          and 'video_scale_integer = "true"' in session() and 'video_scale_integer_scaling = "0"' in session()
          and 'video_crop_overscan = "false"' in session())
    cmd('emud.sock', 'QUIT'); wait(lambda: 'state=idle' in cmd('emud.sock', 'STATUS'))
    check('set core shape + overscale', cmd('emud.sock', 'GAME_SET\t%s\tsnes\taspect\t' % game).startswith('OK')
          and cmd('emud.sock', 'GAME_SET\t%s\tsnes\tscaling\toverscale' % game).startswith('OK'))
    launch('new')
    # Overscale already crops a little to reach its bigger clean factor
    # RetroArch's own global Crop Overscan would needlessly
    # crop more on top of that, so it is turned off only here.
    check('core shape with overscale policy', 'aspect_ratio_index = "22"' in session()
          and 'video_scale_integer = "true"' in session() and 'video_scale_integer_scaling = "1"' in session()
          and 'video_crop_overscan = "false"' in session())
    cmd('emud.sock', 'QUIT'); wait(lambda: 'state=idle' in cmd('emud.sock', 'STATUS'))
    check('set scaling off', cmd('emud.sock', 'GAME_SET\t%s\tsnes\tscaling\toff' % game).startswith('OK'))
    launch('new')
    check('scaling off', 'video_scale_integer = "false"' in session())
    cmd('emud.sock', 'QUIT'); wait(lambda: 'state=idle' in cmd('emud.sock', 'STATUS'))
    check('set scaling smart', cmd('emud.sock', 'GAME_SET\t%s\tsnes\tscaling\tsmart' % game).startswith('OK'))
    launch('new')
    check('scaling smart', 'video_scale_integer = "true"' in session() and 'video_scale_integer_scaling = "2"' in session()
          and open(t + '/bezel').read() == '\n')
    cmd('emud.sock', 'QUIT'); wait(lambda: 'state=idle' in cmd('emud.sock', 'STATUS'))
    # LCD Grid (nightly 3): the sharp filter with a pixel grid, its own preset.
    check('set filter grid', cmd('emud.sock', 'GAME_SET\t%s\tsnes\tfilter\tgrid' % game).startswith('OK'))
    launch('new')
    check('lcd grid preset', '--set-shader %s/shaders/lcd-grid.slangp -L' % emu_share in args())
    cmd('emud.sock', 'QUIT'); wait(lambda: 'state=idle' in cmd('emud.sock', 'STATUS'))
    # The user's own shaders (Discord 2026-12): presets of /userdata/shaders,
    # folders included, are Video Filters; .slangp is Vulkan's, .glslp GL's.
    shaders = ud + '/shaders'
    os.makedirs(shaders + '/crt', exist_ok=True)
    for f in ('crt/Royale.slangp', 'crt/Royale.glslp', 'Dots.glslp', 'Only VK.slangp', 'notes.txt', '.hid.slangp'):
        open(shaders + '/' + f, 'w').write('shaders = "1"\n')
    own = lambda s: [l[12:] for l in cmd('emud.sock', 'GAME_SETTINGS\t%s\t%s' % (game, s)).splitlines() if l.startswith('user_filter=')]
    check('own shaders listed once, in order', own('snes') == ['crt/Royale', 'Dots', 'Only VK'])
    check('a GL core lists the GL ones', own('n64') == ['crt/Royale', 'Dots'])
    check('the list ends the reply', cmd('emud.sock', 'GAME_SETTINGS\t%s\tsnes' % game).endswith('user_filter=Only VK\nend=1\n'))
    for bad in ('user:', 'user:../x', 'user:/etc/x'):
        check('refused: %s' % bad, cmd('emud.sock', 'GAME_SET\t%s\tsnes\tfilter\t%s' % (game, bad)).startswith('ERR'))
    for value, preset, driver in (('user:crt/Royale', 'crt/Royale.slangp', 'vulkan'), ('user:Dots', 'Dots.glslp', 'gl')):
        check('own shader set', cmd('emud.sock', 'GAME_SET\t%s\tsnes\tfilter\t%s' % (game, value)).startswith('OK'))
        launch('new')
        check('own shader %s with %s' % (value, driver), '--set-shader %s/%s -L' % (shaders, preset) in args()
              and 'video_driver = "%s"' % driver in session())
        cmd('emud.sock', 'QUIT'); wait(lambda: 'state=idle' in cmd('emud.sock', 'STATUS'))
    os.remove(shaders + '/Dots.glslp')
    # A .frag made for muOS's players: either driver, converted for it.
    open(shaders + '/LCD.frag', 'w').write('#pragma parameter DARK "Dark" 0.5 0.0 1.0 0.1\nvoid main() {\n'
                                           '  gl_FragColor = texture2D(u_tex, v_uv) * DARK;\n}\n')
    open(shaders + '/Broken.frag', 'wb').write(b'\0\1\2')
    check('.frag listed for every core', own('snes') == ['Broken', 'crt/Royale', 'LCD', 'Only VK']
          and own('n64') == ['Broken', 'crt/Royale', 'LCD'])
    for driver, name in (('vulkan', 'user-shader.slang'), ('gl', 'user-shader.glsl')):
        cmd('emud.sock', 'GAME_SET\t%s\tsnes\tfilter\tuser:LCD' % game)
        cmd('emud.sock', 'GAME_SET\t%s\tsnes\tvideo\t%s' % (game, driver))
        launch('new')
        check('.frag with %s' % driver, '--set-shader %s/emulation/%sp -L' % (run, name) in args()
              and 'shader0 = "%s"' % name in open(run + '/emulation/' + name + 'p').read()
              and 'video_driver = "%s"' % driver in session() and 'DARK' in open(run + '/emulation/' + name).read())
        cmd('emud.sock', 'QUIT'); wait(lambda: 'state=idle' in cmd('emud.sock', 'STATUS'))
    cmd('emud.sock', 'GAME_SET\t%s\tsnes\tvideo\t' % game)
    cmd('emud.sock', 'GAME_SET\t%s\tsnes\tfilter\tuser:Broken' % game)
    launch('new')
    check('a .frag that is none: the default', '--set-shader %s/shaders/global.' % emu_share in args())
    cmd('emud.sock', 'QUIT'); wait(lambda: 'state=idle' in cmd('emud.sock', 'STATUS'))
    os.remove(shaders + '/LCD.frag'); os.remove(shaders + '/Broken.frag')
    cmd('emud.sock', 'GAME_SET\t%s\tsnes\tfilter\tuser:Dots' % game)
    launch('new')
    check('a shader gone from the card: the default', '--set-shader %s/shaders/global.' % emu_share in args())
    cmd('emud.sock', 'QUIT'); wait(lambda: 'state=idle' in cmd('emud.sock', 'STATUS'))
    cmd('emud.sock', 'GAME_SET\t%s\tsnes\tfilter\t' % game)
    cmd('emud.sock', 'GAME_SET\t%s\tsnes\tscaling\t' % game)
    cmd('emud.sock', 'SET\tposition\tcenter')

    # CRT look and bezels.
    check('set crt', cmd('emud.sock', 'SET\tcrt\t1').startswith('OK'))
    launch('new')
    glslp = open(run + '/emulation/session.slangp').read()
    check('crt shader', 'crt.slang' in glslp and '--set-shader %s/emulation/session.slangp' % run in args())
    cmd('emud.sock', 'QUIT'); wait(lambda: 'state=idle' in cmd('emud.sock', 'STATUS'))
    # A shader preset the user saved in RetroArch wins over nuubOS's filter
    # (Discord 2026-12-11, user decision 2026-12-12) unless the game or
    # its system has a Video Filter; the row shows Custom.
    rapre = '%s/users/%s/appdata/retroarch/config' % (ud, user)
    mario = ud + '/roms/snes/Mario.sfc'
    check('no preset, crt default', 'filter_default=crt\n' in cmd('emud.sock', 'GAME_SETTINGS\t%s\tsnes\t%s' % (game, mario)))
    os.makedirs(rapre + '/Snes9x', exist_ok=True)
    for name in ('Mario', 'snes', 'Snes9x'):
        open('%s/Snes9x/%s.slangp' % (rapre, name), 'w').write('shaders = "1"\nshader0 = "dot.glsl"\n')
        check('custom filter default (%s preset)' % name, 'filter_default=custom\n' in cmd('emud.sock', 'GAME_SETTINGS\t%s\tsnes\t%s' % (game, mario)))
        launch('new')
        check('user preset passed (%s)' % name, '--set-shader %s/Snes9x/%s.slangp -L' % (rapre, name) in args())
        cmd('emud.sock', 'QUIT'); wait(lambda: 'state=idle' in cmd('emud.sock', 'STATUS'))
        os.remove('%s/Snes9x/%s.slangp' % (rapre, name))
    # A GLSL preset of the user's (from 1.0, GL) and no slang one: the
    # session stays on GL with it; a slang preset brings Vulkan back.
    open(rapre + '/Snes9x/Snes9x.glslp', 'w').write('shaders = "1"\nshader0 = "dot.glsl"\n')
    check('GLSL preset only: custom', 'filter_default=custom\n' in cmd('emud.sock', 'GAME_SETTINGS\t%s\tsnes\t%s' % (game, mario)))
    launch('new')
    check('GLSL preset only: GL session with it', '--set-shader %s/Snes9x/Snes9x.glslp -L' % rapre in args()
          and 'video_driver = "gl"' in session())
    cmd('emud.sock', 'QUIT'); wait(lambda: 'state=idle' in cmd('emud.sock', 'STATUS'))
    # Video Driver (2026-12-22): Auto (empty) follows the rules above,
    # Vulkan or OpenGL is the user's; only for cores that can use Vulkan.
    check('video driver offered, auto gives GL', 'video_supported=1\nvideo=\nvideo_default=gl\n'
          in cmd('emud.sock', 'GAME_SETTINGS\t%s\tsnes\t%s' % (game, mario)))
    # A Video Filter brings Vulkan whatever the user's presets are: Default
    # must say so, of the game or of the system (report 2026-12-27).
    for verb, who in (('GAME_SET', 'snes'), ('SYSTEM_SET', '')):
        head = '%s\t%s\tsnes' % (verb, game) if who else 'SYSTEM_SET\tsnes'
        cmd('emud.sock', head + '\tfilter\tsharp')
        check('%s filter: Default is Vulkan' % verb, 'video=\nvideo_default=vulkan\n'
              in cmd('emud.sock', 'GAME_SETTINGS\t%s\tsnes\t%s' % (game, mario)))
        launch('new')
        check('%s filter: Vulkan session' % verb, 'video_driver = "vulkan"' in session())
        cmd('emud.sock', 'QUIT'); wait(lambda: 'state=idle' in cmd('emud.sock', 'STATUS'))
        cmd('emud.sock', head + '\tfilter\t')
    check('reject bad video driver', cmd('emud.sock', 'GAME_SET\t%s\tsnes\tvideo\tdx' % game).startswith('ERR'))
    check('video driver vulkan', cmd('emud.sock', 'GAME_SET\t%s\tsnes\tvideo\tvulkan' % game).startswith('OK'))
    check('forced vulkan: setting', 'video=vulkan\n' in cmd('emud.sock', 'GAME_SETTINGS\t%s\tsnes\t%s' % (game, mario)))
    launch('new')
    check('forced vulkan beats the GLSL preset', 'video_driver = "vulkan"' in session()
          and 'Snes9x.glslp' not in args() and '.slangp -L' in args())
    cmd('emud.sock', 'QUIT'); wait(lambda: 'state=idle' in cmd('emud.sock', 'STATUS'))
    cmd('emud.sock', 'GAME_SET\t%s\tsnes\tvideo\t' % game)
    check('system video driver gl', cmd('emud.sock', 'SYSTEM_SET\tsnes\tvideo\tgl').startswith('OK')
          and 'system_video=gl\n' in cmd('emud.sock', 'GAME_SETTINGS\t%s\tsnes\t%s' % (game, mario)))
    os.remove(rapre + '/Snes9x/Snes9x.glslp')
    launch('new')
    check('system gl: GL session', 'video_driver = "gl"' in session()
          and '.glslp -L' in args())
    # A Vulkan session's 2 must not reach GL: RetroArch's Wayland GL
    # context waits for every frame callback with 2 (no fast-forward).
    check('GL session: swap chain of three', 'video_max_swapchain_images = "3"' in session())
    cmd('emud.sock', 'QUIT'); wait(lambda: 'state=idle' in cmd('emud.sock', 'STATUS'))
    cmd('emud.sock', 'SYSTEM_SET\tsnes\tvideo\t')
    open(rapre + '/Snes9x/Snes9x.glslp', 'w').write('shaders = "1"\nshader0 = "dot.glsl"\n')
    open(rapre + '/Snes9x/Snes9x.slangp', 'w').write('shaders = "1"\nshader0 = "dot.slang"\n')
    launch('new')
    check('slang preset wins: Vulkan', '--set-shader %s/Snes9x/Snes9x.slangp -L' % rapre in args()
          and 'video_driver = "vulkan"' in session())
    cmd('emud.sock', 'QUIT'); wait(lambda: 'state=idle' in cmd('emud.sock', 'STATUS'))
    os.remove(rapre + '/Snes9x/Snes9x.glslp')
    open(rapre + '/Snes9x/Snes9x.slangp', 'w').write('shaders = "1"\n')
    check('system settings custom (core preset)', 'filter_default=custom\n' in cmd('emud.sock', 'SYSTEM_SETTINGS\tsnes'))
    check('game filter beats the preset', cmd('emud.sock', 'GAME_SET\t%s\tsnes\tfilter\tsharp' % game).startswith('OK'))
    launch('new')
    check('nuubOS filter with a game filter', '--set-shader %s/shaders/global.slangp -L' % emu_share in args())
    cmd('emud.sock', 'QUIT'); wait(lambda: 'state=idle' in cmd('emud.sock', 'STATUS'))
    cmd('emud.sock', 'GAME_SET\t%s\tsnes\tfilter\t' % game)
    os.remove(rapre + '/Snes9x/Snes9x.slangp')
    seeded = open(rapre + '/global.slangp').read()
    check('seeded global preset is not custom', 'filter_default=crt\n' in cmd('emud.sock', 'GAME_SETTINGS\t%s\tsnes' % game))
    open(rapre + '/global.slangp', 'w').write('shaders = "1"\nshader0 = "mine.slang"\n')
    check('saved global preset is custom', 'filter_default=custom\n' in cmd('emud.sock', 'GAME_SETTINGS\t%s\tsnes' % game))
    # The GL preset belongs to the GL cores (N64): no custom for Vulkan ones.
    open(rapre + '/global.slangp', 'w').write(seeded)
    seeded_gl = open(rapre + '/global.glslp').read()
    open(rapre + '/global.glslp', 'w').write('shaders = "1"\nshader0 = "mine.glsl"\n')
    # A GLSL preset of the user's and no slang one: GL for Vulkan cores too.
    check('GLSL global preset is custom for Vulkan cores', 'filter_default=custom\n' in cmd('emud.sock', 'GAME_SETTINGS\t%s\tsnes' % game))
    check('GL preset is the N64 core\'s', 'filter_default=custom\n' in cmd('emud.sock', 'GAME_SETTINGS\t%s\tn64' % game))
    open(rapre + '/global.glslp', 'w').write(seeded_gl)
    # A copy of the seed before nightly 3 (sharp bilinear) is nuubOS's:
    # replaced by the current seed at the next launch, never custom.
    open(rapre + '/global.glslp', 'w').write(open(emu_share + '/shaders/global-1.glslp').read())
    check('old seeded preset is not custom', 'filter_default=crt\n' in cmd('emud.sock', 'GAME_SETTINGS\t%s\tsnes' % game)
          and open(rapre + '/global.glslp').read() == seeded_gl)
    check('set bezels', cmd('emud.sock', 'SET\tbezels\t1').startswith('OK'))
    launch('new')
    glslp = open(run + '/emulation/session.slangp').read()
    # RetroArch draws the bezel (patch 0010); the picture keeps its shader.
    bz = open(t + '/bezel').read().split()
    check('bezel', 'crt.slang' in glslp and 'aspect_ratio_index = "22"' in session()
          and len(bz) == 15 and bz[3] == '0' and bz[4] == '-' and bz[5].endswith('/bezel-logo.png'))
    check('no theme bezel by default', not os.path.exists(t + '/theme-bezel'))
    cmd('emud.sock', 'QUIT'); wait(lambda: 'state=idle' in cmd('emud.sock', 'STATUS'))
    # The user's own bezels (user, 2027-01-01): images of /userdata/bezels,
    # also in folders by resolution as muOS's packs, and RetroArch's .cfg.
    bezels = ud + '/bezels'
    png = lambda w, h: b'\x89PNG\r\n\x1a\n\0\0\0\rIHDR' + w.to_bytes(4, 'big') + h.to_bytes(4, 'big')
    check('the folder is made at the start', os.path.isdir(bezels))
    for path, w, h in (('640x480/perkele/Grid One.png', 640, 480), ('720x480/perkele/Wide.png', 720, 480),
                       ('1280x960/perkele/Grid One.png', 1280, 960), ('Mine.png', 1600, 1200), ('Tv.png', 1920, 1080),
                       ('notes.txt', 1, 1)):
        os.makedirs(os.path.dirname(bezels + '/' + path), exist_ok=True)
        open(bezels + '/' + path, 'wb').write(png(w, h))
    open(bezels + '/Ra.cfg', 'w').write('overlays = 1\n')
    gset = lambda: cmd('emud.sock', 'GAME_SETTINGS\t%s\tsnes' % game)
    ownb = lambda: [l[11:] for l in gset().splitlines() if l.startswith('user_bezel=')]
    check('own bezels of this screen, once', ownb() == ['Mine', 'perkele/Grid One', 'Ra'])
    check('bezel fields', 'bezel_supported=1\nbezel=\nbezel_default=on\nsystem_bezel=\n' in gset())
    screen(True); open(t + '/hdmi-enabled', 'w').write('enabled\n')
    check('own bezels on a TV', ownb() == ['Ra', 'Tv'])
    screen(False); os.remove(t + '/hdmi-enabled')
    for bad in ('user:', 'user:../x', 'maybe'):
        check('bezel refused: %s' % bad, cmd('emud.sock', 'GAME_SET\t%s\tsnes\tbezel\t%s' % (game, bad)).startswith('ERR'))
    def bezel(value, scope='GAME_SET\t%s\tsnes' % game):
        for f in ('/bezel', '/theme-bezel'):
            if os.path.exists(t + f): os.remove(t + f)
        check('set bezel ' + value, cmd('emud.sock', scope + '\tbezel\t' + value).startswith('OK'))
        launch('new')
        s, e = session(), open(t + '/bezel').read().strip()
        cmd('emud.sock', 'QUIT'); wait(lambda: 'state=idle' in cmd('emud.sock', 'STATUS'))
        return s, e
    for value, target in (('user:perkele/Grid One', '640x480/perkele/Grid One.png'), ('user:Mine', 'Mine.png')):
        s, e = bezel(value)
        check("%s: RetroArch's overlay, not nuubOS's" % value, 'input_overlay_enable = "true"' in s and not e
              and 'input_overlay = "%s/emulation/bezel.cfg"' % run in s
              and os.readlink(run + '/emulation/bezel.png') == bezels + '/' + target
              and '"%s/emulation/bezel.png"' % run in open(run + '/emulation/bezel.cfg').read())
    check("the user's RetroArch file keeps no overlay", 'bezel.cfg' not in open('%s/users/%s/appdata/retroarch/retroarch.cfg' % (ud, user)).read())
    s, e = bezel('user:Ra')
    check('own .cfg passed as it is', 'input_overlay = "%s/Ra.cfg"' % bezels in s and not e)
    s, e = bezel('user:perkele/Wide')
    check("for another screen: nuubOS's", 'input_overlay' not in s and e)
    s, e = bezel('off')
    check('bezel off for the game', 'input_overlay' not in s and not e)
    cmd('emud.sock', 'SET\tbezels\t0')
    s, e = bezel('on')
    check('bezel on for the game', 'input_overlay' not in s and e)
    cmd('emud.sock', 'GAME_SET\t%s\tsnes\tbezel\t' % game)
    s, e = bezel('user:Mine', 'SYSTEM_SET\tsnes')
    check("the game follows its system's bezel", 'input_overlay_enable = "true"' in s and 'system_bezel=user:Mine\n' in gset())
    os.remove(t + '/render-node')
    s, e = bezel('user:Mine', 'SYSTEM_SET\tsnes')
    check("no GPU: drawn as a theme's full image", 'input_overlay' not in s and e
          and open(t + '/theme-bezel').read() == 'matte solid 0 0 0\nfull 1.3333 %s/emulation/bezel.png\n' % run)
    open(t + '/render-node', 'w').close()
    cmd('emud.sock', 'SYSTEM_SET\tsnes\tbezel\t'); cmd('emud.sock', 'SET\tbezels\t1')
    # The theme's game look (games.conf): bezel parts for RetroArch (patch
    # 0019) and its shader where nuubOS's default would be.
    th = ud + '/themes/toy'
    os.makedirs(th + '/compiled', exist_ok=True); os.makedirs(th + '/img', exist_ok=True)
    open(th + '/compiled/manifest.conf', 'w').write('id=toy\nmoods=night\n')
    open(th + '/compiled/tokens-night.conf', 'w').write('background=#102030\naccent=#ff0080\n')
    open(th + '/img/frame.png', 'w').write('png'); open(th + '/img/star.png', 'w').write('png')
    open(th + '/img/full.png', 'w').write('png')
    open(th + '/compiled/games.conf', 'w').write(
        'default.shader.id=grid\n'
        'default.bezel.matte.color=#000000\n'
        'systems.snes.bezel.matte.from=background\nsystems.snes.bezel.matte.to=#ffffff\n'
        'systems.snes.bezel.frame.image=img/frame.png\n'
        'systems.snes.bezel.frame.slice.0=4\nsystems.snes.bezel.frame.slice.1=5\n'
        'systems.snes.bezel.frame.slice.2=6\nsystems.snes.bezel.frame.slice.3=7\n'
        'systems.snes.bezel.decor.0.at=left\nsystems.snes.bezel.decor.0.image=img/star.png\n'
        'systems.snes.bezel.decor.0.min_gap=60\nsystems.snes.bezel.decor.0.alt=logo\nsystems.snes.bezel.decor.0.stand=true\n'
        'systems.snes.bezel.matte.texture=img/star.png\nsystems.snes.bezel.tint=accent\n'
        'systems.snes.bezel.edge.top.image=img/star.png\nsystems.snes.bezel.edge.top.height=30\n'
        'systems.snes.bezel.edge.bottom.image=../escape.png\n'
        'systems.snes.bezel.decor.1.at=right\nsystems.snes.bezel.decor.1.logo=true\n'
        'systems.snes.bezel.decor.2.at=top\nsystems.snes.bezel.decor.2.image=../escape.png\n'
        'systems.snes.bezel.full.4:3=img/full.png\n'
        'systems.snes.shader.id=crt\nsystems.snes.shader.strength=0.4\n')
    sconf = state + '/' + user + '/settings.conf'
    old_settings = open(sconf).read() if os.path.exists(sconf) else None
    open(sconf, 'a').write('THEME=toy\nMOOD=night\n')
    launch('new')
    tb = open(t + '/theme-bezel').read().splitlines() if wait(lambda: os.path.exists(t + '/theme-bezel')) else []
    check('theme bezel parts', tb == ['matte gradient 0.063 0.125 0.188 1.000 1.000 1.000 180.0',
                                      'tint 1.000 0.000 0.502',
                                      'matte texture %s/img/star.png' % th,
                                      'edge top 30 %s/img/star.png' % th,
                                      'frame %s/img/frame.png 4 5 6 7' % th,
                                      'decor left 60 %s/img/star.png logo stand' % th,
                                      'decor right 0 logo -',
                                      'full 1.3333 %s/img/full.png' % th] or print(tb))
    check('the bezel knows its console', open(t + '/bezel-console').read() == '#97959c|-|plain|dpad|abxy|#6d62ae|-\n')
    check('nuubOS bezel kept with the theme one', len(open(t + '/bezel').read().split()) == 15)
    # SNES is a TV system with the CRT look on: the theme's shader stays out.
    check('theme shader not over the CRT look', 'CRT_SCANLINES' not in open(run + '/emulation/session.slangp').read())
    cmd('emud.sock', 'QUIT'); wait(lambda: 'state=idle' in cmd('emud.sock', 'STATUS'))
    gs = cmd('emud.sock', 'GAME_SETTINGS\t%s\tnes' % game); check('theme shader is the default filter', 'filter_default=grid\n' in gs or print(gs))
    if old_settings is None:
        os.remove(sconf)
    else:
        open(sconf, 'w').write(old_settings)
    # Cheats.
    cmd('emud.sock', 'SET\tbezels\t0')
    check('cheats need a game', cmd('emud.sock', 'CHEATS').startswith('ERR no-session'))
    if os.path.exists(t + '/cheats-loaded'):
        os.remove(t + '/cheats-loaded')
    launch('new')
    # RetroArch's own saved cheats of the game are cleared without the user's.
    check('no cheats cleared at launch', wait(lambda: os.path.exists(t + '/cheats-loaded'))
          and open(t + '/cheats-loaded').read() == 'CHEATS_LOAD\n')
    ch = cmd('emud.sock', 'CHEATS')
    lists = [l.split('=', 1)[1].split('\t')[1] for l in ch.splitlines() if l.startswith('list=')]
    check('cheat lists ranked', lists == ['Mario', 'Mario (USA)', 'Mario (USA) (Game Genie)', 'Mario (Demo)'])
    check('game lists extracted', os.path.exists(coll + '/Mario (USA) (Game Genie).cht')
          and not os.path.exists(coll + '/Zelda (USA).cht')
          and not os.path.exists(ud + '/cheats/libretro/Nintendo - Game Boy'))
    check('cheats of the best list', 'available=1\n' in ch and 'file=%s/cheats/snes/Mario.cht\n' % ud in ch
          and 'cheat=0\t0\tLives\n' in ch and 'cheat=1\t0\tCoins\n' in ch and 'cheat=2\t0\t\n' in ch)
    check('cheat on', cmd('emud.sock', 'CHEAT_SET\t1\t1') == 'OK\n')
    sc = open(run + '/emulation/session.cht').read()
    check('session cheats', 'cheat1_enable = "true"' in sc and 'cheat0_enable' not in sc and 'cheat0_code' in sc)
    check('cheats loaded', wait(lambda: os.path.exists(t + '/cheats-loaded') and
          'CHEATS_LOAD %s/emulation/session.cht' % run in open(t + '/cheats-loaded').read()))
    check('cheats count', 'cheats_on=1\n' in cmd('emud.sock', 'STATUS'))
    check('cheat shown on', 'cheat=1\t1\tCoins\n' in cmd('emud.sock', 'CHEATS'))
    conf = open('%s/users/%s/appdata/nuubos-emulation/games/%s.conf' % (ud, user, game)).read()
    check('cheats stored', 'cheat_file=%s/cheats/snes/Mario.cht\n' % ud in conf and 'cheats=1\n' in conf)
    check('reject other list', cmd('emud.sock', 'CHEAT_FILE\t%s/Zelda (USA).cht' % coll) == 'ERR list\n')
    check('pick list', cmd('emud.sock', 'CHEAT_FILE\t%s/Mario (USA).cht' % coll) == 'OK\n')
    check('picked list clears', 'cheats_on=0\n' in cmd('emud.sock', 'STATUS')
          and 'file=%s/Mario (USA).cht\n' % coll in cmd('emud.sock', 'CHEATS'))
    check('cheat on again', cmd('emud.sock', 'CHEAT_SET\t0\t1') == 'OK\n')
    cmd('emud.sock', 'QUIT'); wait(lambda: 'state=idle' in cmd('emud.sock', 'STATUS'))
    os.remove(t + '/cheats-loaded')
    # A new collection removed the extracted files: the chosen one comes back.
    os.remove(coll + '/Mario (USA).cht')
    launch('new')
    check('cheats at launch', wait(lambda: os.path.exists(t + '/cheats-loaded'))
          and 'cheats_on=1\n' in cmd('emud.sock', 'STATUS'))
    cmd('emud.sock', 'QUIT'); wait(lambda: 'state=idle' in cmd('emud.sock', 'STATUS'))
    open(state + '/' + user + '/secrets/retroachievements.conf', 'w').write(
        'USERNAME=alice\nTOKEN=tok123\nENABLED=1\nHARDCORE=1\n')
    os.remove(t + '/cheats-loaded')
    launch('new')
    check('no cheats in hardcore', 'available=0\nreason=hardcore\n' in cmd('emud.sock', 'CHEATS')
          and cmd('emud.sock', 'CHEAT_SET\t1\t1') == 'ERR hardcore\n'
          and wait(lambda: os.path.exists(t + '/cheats-loaded'))
          and open(t + '/cheats-loaded').read() == 'CHEATS_LOAD\n')
    check('no netplay in hardcore', cmd('emud.sock', 'NETPLAY_HOST') == 'ERR hardcore\n')
    cmd('emud.sock', 'QUIT'); wait(lambda: 'state=idle' in cmd('emud.sock', 'STATUS'))
    open(state + '/' + user + '/secrets/retroachievements.conf', 'w').write(
        'USERNAME=alice\nTOKEN=tok123\nENABLED=1\nHARDCORE=0\n')

    # The offline achievements proxy: the game does not wait for it, what is
    # asked of it meanwhile is answered when it is up.
    if os.path.exists('/usr/bin/python3'):
        before = time.time()
        launch('new')
        took = time.time() - before
        with socket.create_connection(('127.0.0.1', 47380), 5) as c:
            c.settimeout(10)
            c.sendall(b'login')
            check('a game does not wait for the offline proxy (%.2f s)' % took, took < 1.2)
            check('the proxy answers what waited', c.recv(8) == b'here')
        cmd('emud.sock', 'QUIT'); wait(lambda: 'state=idle' in cmd('emud.sock', 'STATUS'))

    # Netplay: Host Game closes the game and starts it again as a host.
    os.makedirs(state + '/' + user, exist_ok=True)
    open(state + '/' + user + '/profile.conf', 'w').write('USER_NAME=Alice\n')
    launch('new')
    sess = session()
    check('netplay session keys', 'netplay_nickname = "Alice"' in sess and 'netplay_public_announce = "false"' in sess
          and 'netplay_ip_port = "55435"' in sess)
    check('netplay off', 'netplay=off\n' in cmd('emud.sock', 'STATUS'))
    # The quit of Host Game is not the player's: it goes on from here with
    # Automatic Save off too, and the next start is from the beginning.
    cmd('emud.sock', 'GAME_SET\t%s\tsnes\tautosave\toff' % game)
    cmd('emud.sock', 'QUIT'); wait(lambda: 'state=idle' in cmd('emud.sock', 'STATUS'))
    launch()
    os.remove(t + '/args')
    check('host game', cmd('emud.sock', 'NETPLAY_HOST') == 'OK\n')
    check('relaunched as host', wait(lambda: os.path.exists(t + '/args') and '--host' in args()))
    check('hosting with a player', wait(lambda: 'netplay=host\nnetplay_peers=1\nnetplay_peer=bob\n' in cmd('emud.sock', 'STATUS')))
    check('resumed from the saved progress', '--entryslot' in args())
    check('no cheats with netplay', 'reason=netplay' in cmd('emud.sock', 'CHEATS'))
    check('host twice refused', cmd('emud.sock', 'NETPLAY_HOST') == 'ERR busy\n')
    check('stop hosting', cmd('emud.sock', 'NETPLAY_STOP') == 'OK\n')
    check('netplay off again', wait(lambda: 'netplay=off\n' in cmd('emud.sock', 'STATUS')))
    cmd('emud.sock', 'QUIT'); wait(lambda: 'state=idle' in cmd('emud.sock', 'STATUS'))
    check('the next start is from the beginning', launch() and '--entryslot' not in args())
    cmd('emud.sock', 'QUIT'); wait(lambda: 'state=idle' in cmd('emud.sock', 'STATUS'))
    cmd('emud.sock', 'GAME_SET\t%s\tsnes\tautosave\t' % game)
    check('reject bad join', cmd('emud.sock', 'LAUNCH\t%s\tnew\tconnect:1.2.3:55435:snes9x' % game) == 'ERR net\n')
    check('reject join core', cmd('emud.sock', 'LAUNCH\t%s\tnew\tconnect:192.168.1.9:55435:gpsp' % game) == 'ERR no-core\n')
    os.remove(t + '/args')
    check('join', cmd('emud.sock', 'LAUNCH\t%s\tresume\tconnect:192.168.1.9:55436:mesen-s' % game) == 'OK\n')
    check('join args', wait(lambda: os.path.exists(t + '/args')) and '--connect 192.168.1.9 --port 55436' in args()
          and '--entryslot' not in args() and 'mesen-s_libretro.so' in open(t + '/launched-core').read())
    cmd('emud.sock', 'QUIT'); wait(lambda: 'state=idle' in cmd('emud.sock', 'STATUS'))

    # Save and save-state folder sorting (by system or by core).
    def run_raw(sock_cmd):
        for f in ('/args', '/last-session.cfg'):
            if os.path.exists(t + f): os.remove(t + f)
        ok = cmd('emud.sock', sock_cmd).startswith('OK')
        return ok and wait(lambda: os.path.exists(t + '/args') and os.path.exists(t + '/last-session.cfg')
                           and 'user_language =' in open(t + '/last-session.cfg').read())

    check('reject bad save_sort', cmd('emud.sock', 'SET\tsave_sort\tcontent').startswith('ERR'))
    check('reject bad state_sort', cmd('emud.sock', 'SET\tstate_sort\tinvalid').startswith('ERR'))
    check('set save_sort core', cmd('emud.sock', 'SET\tsave_sort\tcore').startswith('OK'))
    check('set state_sort core', cmd('emud.sock', 'SET\tstate_sort\tcore').startswith('OK'))
    st1 = cmd('emud.sock', 'SETTINGS')
    check('sort settings stored', 'save_sort=core\n' in st1 and 'state_sort=core\n' in st1)

    # Launch and save state with snes9x (.info corename = Snes9x).
    check('launch core sort snes9x', launch('new'))
    sess = session()
    check('snes9x dirs in session',
          ('savefile_directory = "%s/users/%s/saves/Snes9x"' % (ud, user)) in sess
          and ('savestate_directory = "%s/users/%s/states/Snes9x"' % (ud, user)) in sess
          and 'sort_savefiles_enable = "false"' in sess
          and 'sort_savestates_enable = "false"' in sess)
    check('save state in Snes9x dir', cmd('emud.sock', 'SAVE_STATE').startswith('OK'))
    idle_state()
    check('Snes9x state file created', os.path.exists('%s/users/%s/states/Snes9x/Mario.state' % (ud, user)))
    cmd('emud.sock', 'QUIT'); wait(lambda: 'state=idle' in cmd('emud.sock', 'STATUS'))
    check('STATES shows Snes9x state', 'state=0\t' in cmd('emud.sock', 'STATES\t' + game))

    # Switch core to mesen-s (.info corename = Mesen-S): Snes9x states are not loaded.
    check('switch core to mesen-s', cmd('emud.sock', 'GAME_SET\t%s\tsnes\tcore\tmesen-s' % game).startswith('OK'))
    check('STATES empty for mesen-s', 'state=' not in cmd('emud.sock', 'STATES\t' + game))
    check('launch resume mesen-s', launch())
    sess = session()
    check('mesen-s dirs without entryslot',
          ('savefile_directory = "%s/users/%s/saves/Mesen-S"' % (ud, user)) in sess
          and ('savestate_directory = "%s/users/%s/states/Mesen-S"' % (ud, user)) in sess
          and '--entryslot' not in args())
    check('save state in Mesen-S dir', cmd('emud.sock', 'SAVE_STATE').startswith('OK'))
    idle_state()
    check('Mesen-S state file created', os.path.exists('%s/users/%s/states/Mesen-S/Mario.state' % (ud, user)))
    cmd('emud.sock', 'QUIT'); wait(lambda: 'state=idle' in cmd('emud.sock', 'STATUS'))

    # Switching back to snes9x restores its STATES listing and resume behavior.
    check('clear core override', cmd('emud.sock', 'GAME_SET\t%s\tsnes\tcore\t' % game).startswith('OK'))
    check('STATES restores Snes9x state', 'state=0\t' in cmd('emud.sock', 'STATES\t' + game))
    check('launch resume snes9x again', launch())
    check('snes9x resumes with entryslot', '--entryslot ' in args())
    cmd('emud.sock', 'QUIT'); wait(lambda: 'state=idle' in cmd('emud.sock', 'STATUS'))

    # A core without a .info file (bsnes) falls back to the core id folder.
    check('switch core to bsnes', cmd('emud.sock', 'GAME_SET\t%s\tsnes\tcore\tbsnes' % game).startswith('OK'))
    check('launch bsnes', launch('new'))
    sess = session()
    check('bsnes fallback dirs',
          ('savefile_directory = "%s/users/%s/saves/bsnes"' % (ud, user)) in sess
          and ('savestate_directory = "%s/users/%s/states/bsnes"' % (ud, user)) in sess)
    cmd('emud.sock', 'QUIT'); wait(lambda: 'state=idle' in cmd('emud.sock', 'STATUS'))
    cmd('emud.sock', 'GAME_SET\t%s\tsnes\tcore\t' % game)

    # Mixed sorting: save_sort=system with state_sort=core.
    check('mixed save=system state=core', cmd('emud.sock', 'SET\tsave_sort\tsystem').startswith('OK'))
    check('launch mixed', launch('new'))
    sess = session()
    check('mixed dirs',
          ('savefile_directory = "%s/users/%s/saves/snes"' % (ud, user)) in sess
          and ('savestate_directory = "%s/users/%s/states/Snes9x"' % (ud, user)) in sess)
    cmd('emud.sock', 'QUIT'); wait(lambda: 'state=idle' in cmd('emud.sock', 'STATUS'))

    # One folder (RetroArch's default) and the games' folder under roms.
    check('accept flat and folder', cmd('emud.sock', 'SET\tsave_sort\tflat').startswith('OK')
          and cmd('emud.sock', 'SET\tstate_sort\tfolder').startswith('OK'))
    check('launch flat/folder', launch('new'))
    sess = session()
    check('flat saves, folder states',
          ('savefile_directory = "%s/users/%s/saves"' % (ud, user)) in sess
          and ('savestate_directory = "%s/users/%s/states/snes"' % (ud, user)) in sess
          and 'sort_savefiles_by_content_enable = "false"' in sess)
    cmd('emud.sock', 'QUIT'); wait(lambda: 'state=idle' in cmd('emud.sock', 'STATUS'))
    yoshi = [l for l in cmd('libraryd.sock', 'GAMES\tsystem:snes').splitlines() if 'Yoshi' in l][0].split('=')[1].split('\t')[0]
    check('launch alias folder game', run_raw('LAUNCH\t%s\tnew' % yoshi))
    sess = session()
    check('folder states named after the alias folder',
          ('savestate_directory = "%s/users/%s/states/superfamicom"' % (ud, user)) in sess)
    check('save state in the alias folder', cmd('emud.sock', 'SAVE_STATE').startswith('OK'))
    idle_state()
    check('alias folder state file', os.path.exists('%s/users/%s/states/superfamicom/Yoshi.state' % (ud, user)))
    cmd('emud.sock', 'QUIT'); wait(lambda: 'state=idle' in cmd('emud.sock', 'STATUS'))
    check('STATES finds the alias folder state', 'state=0\t' in cmd('emud.sock', 'STATES\t' + yoshi))
    cmd('emud.sock', 'SET\tstate_sort\tflat')
    check('STATES flat does not see it', 'state=' not in cmd('emud.sock', 'STATES\t' + yoshi))
    cmd('emud.sock', 'SET\tsave_sort\tfolder')
    check('launch menu with folder sort', run_raw('MENU'))
    sess = session()
    check('menu folder sort flags',
          'sort_savefiles_by_content_enable = "true"' in sess
          and 'sort_savestates_by_content_enable = "false"' in sess
          and 'sort_savefiles_enable = "false"' in sess)
    cmd('emud.sock', 'QUIT'); wait(lambda: 'state=idle' in cmd('emud.sock', 'STATUS'))
    cmd('emud.sock', 'SET\tstate_sort\tcore')

    # Standalone RetroArch menu (MENU) mirrors save_sort/state_sort to sort_*_enable.
    cmd('emud.sock', 'SET\tsave_sort\tcore')
    check('launch menu with core sort', run_raw('MENU'))
    sess = session()
    check('menu core sort flags',
          ('savefile_directory = "%s/users/%s/saves"' % (ud, user)) in sess
          and ('savestate_directory = "%s/users/%s/states"' % (ud, user)) in sess
          and 'sort_savefiles_enable = "true"' in sess
          and 'sort_savestates_enable = "true"' in sess)
    cmd('emud.sock', 'QUIT'); wait(lambda: 'state=idle' in cmd('emud.sock', 'STATUS'))
    cmd('emud.sock', 'SET\tsave_sort\tsystem')
    cmd('emud.sock', 'SET\tstate_sort\tsystem')
    check('launch menu with system sort', run_raw('MENU'))
    sess = session()
    check('menu system sort flags',
          'sort_savefiles_enable = "false"' in sess and 'sort_savestates_enable = "false"' in sess)
    cmd('emud.sock', 'QUIT'); wait(lambda: 'state=idle' in cmd('emud.sock', 'STATUS'))

    # PPSSPP folder-format game (EBOOT.PBP) switches mount point between GAME/ and PSP/GAME/.
    psp = [l for l in cmd('libraryd.sock', 'GAMES\tsystem:psp').splitlines() if l.startswith('game=')][0].split('=')[1].split('\t')[0]
    check('launch psp system sort', run_raw('LAUNCH\t%s\tnew' % psp))
    check('psp system game mount', os.path.isdir('%s/users/%s/saves/psp/GAME/HomeBrew' % (ud, user)))
    cmd('emud.sock', 'QUIT'); wait(lambda: 'state=idle' in cmd('emud.sock', 'STATUS'))
    cmd('emud.sock', 'SET\tsave_sort\tcore')
    cmd('emud.sock', 'SET\tstate_sort\tcore')
    check('launch psp core sort', run_raw('LAUNCH\t%s\tnew' % psp))
    sess = session()
    check('psp core game mount and states',
          os.path.isdir('%s/users/%s/saves/PPSSPP-nuubOS/PSP/GAME/HomeBrew' % (ud, user))
          and ('savestate_directory = "%s/users/%s/states/PPSSPP-nuubOS/HomeBrew"' % (ud, user)) in sess)
    check('psp core save state', cmd('emud.sock', 'SAVE_STATE').startswith('OK'))
    idle_state()
    check('psp core state file', os.path.exists('%s/users/%s/states/PPSSPP-nuubOS/HomeBrew/EBOOT.state' % (ud, user)))
    cmd('emud.sock', 'QUIT'); wait(lambda: 'state=idle' in cmd('emud.sock', 'STATUS'))
    check('psp STATES core sort', 'state=0\t' in cmd('emud.sock', 'STATES\t' + psp))

    # Restore defaults for subsequent tests.
    cmd('emud.sock', 'SET\tsave_sort\tsystem')
    cmd('emud.sock', 'SET\tstate_sort\tsystem')

    # User changes in RetroArch win over nuubOS's defaults (user decision
    # 2026-12-21), nuubOS's explicit Game Settings win over them, Reset
    # Emulator Settings forgets them.
    def ra_session(change=None):
        if change:
            open(t + '/ra-user-change', 'w').write(change)
        cmd('emud.sock', 'LAUNCH\t%s\tnew' % game)
        wait(lambda: 'state=running' in cmd('emud.sock', 'STATUS'))
        cmd('emud.sock', 'QUIT'); wait(lambda: 'state=idle' in cmd('emud.sock', 'STATUS'))
        if os.path.exists(t + '/ra-user-change'): os.remove(t + '/ra-user-change')
        return open(t + '/last-session.cfg').read()
    learned = radir + '/nuubos-user-changes.cfg'
    if os.path.exists(learned): os.remove(learned)
    ra_session('video_smooth = "true"\nvideo_font_size = "20.000000"\n')
    lt = open(learned).read() if os.path.exists(learned) else ''
    check('RetroArch menu changes learned', 'video_smooth = "true"' in lt and 'video_font_size = "20.000000"' in lt
          and 'aspect_ratio_index' not in lt)
    sc = ra_session()
    check('learned changes win over the defaults', 'video_smooth = "true"\n' in sc and 'video_font_size = "20.000000"\n' in sc)
    check('user retroarch.cfg keeps its own value', 'video_font_size = "20.000000"' not in open(radir + '/retroarch.cfg').read())
    cmd('emud.sock', 'GAME_SET\t%s\tsnes\tfilter\tsharp' % game)
    check('an explicit nuubOS choice wins', 'video_smooth = "false"\n' in ra_session())
    cmd('emud.sock', 'GAME_SET\t%s\tsnes\tfilter\t' % game)
    import shutil
    keep = {f: open(radir + '/' + f).read() for f in ('retroarch-core-options.cfg', 'core-option-updates')
            if os.path.exists(radir + '/' + f)}
    shutil.copytree(radir + '/config', t + '/config-keep')
    check('reset forgets the learned changes', cmd('emud.sock', 'RESET_RETROARCH').startswith('OK') and not os.path.exists(learned))
    # The rest of this test needs the user's options as they were.
    for f, text in keep.items():
        open(radir + '/' + f, 'w').write(text)
    shutil.copytree(t + '/config-keep', radir + '/config')
    check('defaults again after the reset', 'video_smooth = "false"\n' in ra_session())

    # Standalone emulator (nightly 4): a choice next to the cores, launched
    # with the session's folders, driven with RetroArch's commands.
    gs = cmd('emud.sock', 'GAME_SETTINGS\t%s\tpsp' % psp)
    check('standalone listed with the cores', 'cores=ppsspp_nuubos,ppsspp_standalone\n' in gs
          and 'core_default=ppsspp_nuubos\n' in gs)
    # The real matrix puts the standalone first for PSP (nightly 4): a launch
    # that needs RetroArch and names no emulator takes the libretro core.
    conf = open(emu_share + '/cores.conf').read()
    open(emu_share + '/cores.conf', 'w').write(conf.replace('psp|ppsspp_nuubos,ppsspp_standalone',
                                                            'psp|ppsspp_standalone,ppsspp_nuubos'))
    check('standalone as the system default', 'core_default=ppsspp_standalone\n'
          in cmd('emud.sock', 'GAME_SETTINGS\t%s\tpsp' % psp))
    r = cmd('emud.sock', 'LAUNCH\t%s\tnew\thost' % psp)
    check('standalone default: netplay takes the libretro core', r.startswith('OK')
          and 'core=ppsspp_nuubos\n' in cmd('emud.sock', 'STATUS'))
    cmd('emud.sock', 'QUIT'); wait(lambda: 'state=idle' in cmd('emud.sock', 'STATUS'))
    open(emu_share + '/cores.conf', 'w').write(conf)
    check('standalone chosen', cmd('emud.sock', 'GAME_SET\t%s\tpsp\tcore\tppsspp_standalone' % psp).startswith('OK'))
    check('standalone refuses netplay', cmd('emud.sock', 'LAUNCH\t%s\tnew\thost' % psp) == 'ERR net\n')
    for f in ('sa-env', 'sa-args'):
        if os.path.exists(t + '/' + f): os.remove(t + '/' + f)
    check('standalone launch', cmd('emud.sock', 'LAUNCH\t%s\tnew' % psp).startswith('OK')
          and wait(lambda: os.path.exists(t + '/sa-env')))
    env = open(t + '/sa-env').read()
    base = '%s/users/%s' % (ud, user)
    check('standalone folders', ('NUUBOS_STATE_BASE=%s/states/psp/HomeBrew/EBOOT\n' % base) in env
          and ('NUUBOS_SAVES=%s/saves/psp\n' % base) in env
          and ('NUUBOS_CONFIG=%s/appdata/ppsspp_standalone\n' % base) in env
          and 'NUUBOS_ENTRY_STATE' not in env and 'NUUBOS_SYSTEM=psp\n' in env
          and 'NUUBOS_PICTURE_POSITION=center\n' in env)
    check('standalone gets Aspect, Scaling and Filter', 'NUUBOS_PICTURE_ASPECT=core\n' in env
          and 'NUUBOS_PICTURE_EXPLICIT=\n' in env
          and 'NUUBOS_PICTURE_INTEGER=0\n' in env and 'NUUBOS_PICTURE_FILTER=sharp\n' in env)
    check('standalone gets the gamepad mapping', ',nuubOS Gamepad,a:b0,b:b1,y:b2,x:b3,' in open(t + '/sa-env').read())
    check('standalone gets the game', open(t + '/sa-args').read().strip().endswith('EBOOT.PBP'))
    st = cmd('emud.sock', 'STATUS')
    check('standalone in the snapshot', 'standalone=1\n' in st and 'core=ppsspp_standalone\n' in st)
    check('standalone: no cheats', 'reason=standalone' in cmd('emud.sock', 'CHEATS'))
    check('standalone save state', cmd('emud.sock', 'SAVE_STATE').startswith('OK'))
    idle_state()
    check('standalone state file', os.path.exists(base + '/states/psp/HomeBrew/EBOOT.state'))
    cmd('emud.sock', 'QUIT'); wait(lambda: 'state=idle' in cmd('emud.sock', 'STATUS'))
    os.remove(t + '/sa-env')
    # Its states (PPSSPP's own file) and the libretro core's (RetroArch's).
    psp_state = base + '/states/psp/HomeBrew/EBOOT.state'
    kept = {n: open(psp_state + n, 'rb').read() for n in ('', '1') if os.path.exists(psp_state + n)}
    open(psp_state, 'wb').write((5).to_bytes(4, 'little') + b'\0' * 60); open(psp_state + '1', 'wb').write(ra_state(None))
    def psp_states():
        return [l.split('\t')[4:] for l in cmd('emud.sock', 'STATES\t' + psp).splitlines() if l.startswith(('state=0\t', 'state=1\t'))]
    check('psp: the core\'s state named for the standalone', psp_states() == [[], ['PPSSPP-nuubOS', '1']])
    cmd('emud.sock', 'GAME_SET\t%s\tpsp\tcore\tppsspp_nuubos' % psp)
    check('psp: the standalone\'s state named for the core', psp_states() == [['PPSSPP Standalone', '0'], []])
    cmd('emud.sock', 'GAME_SET\t%s\tpsp\tcore\tppsspp_standalone' % psp)
    os.remove(psp_state + '1')
    for n in kept: open(psp_state + n, 'wb').write(kept[n])
    check('standalone resume', cmd('emud.sock', 'LAUNCH\t%s' % psp).startswith('OK')
          and wait(lambda: os.path.exists(t + '/sa-env')))
    check('standalone resumes from its state', ('NUUBOS_ENTRY_STATE=%s/states/psp/HomeBrew/EBOOT.state' % base)
          in open(t + '/sa-env').read())
    cmd('emud.sock', 'QUIT'); wait(lambda: 'state=idle' in cmd('emud.sock', 'STATUS'))
    # No automatic slot in the emulator: without rotation emud asks for it.
    cmd('emud.sock', 'SET\tslot_rotation\t0')
    auto = base + '/states/psp/HomeBrew/EBOOT.state.auto'
    if os.path.exists(auto): os.remove(auto)
    os.remove(t + '/sa-env')
    cmd('emud.sock', 'LAUNCH\t%s\tnew' % psp); wait(lambda: os.path.exists(t + '/sa-env'))
    cmd('emud.sock', 'QUIT'); wait(lambda: 'state=idle' in cmd('emud.sock', 'STATUS'))
    check('standalone quit writes the automatic state', os.path.exists(auto))
    cmd('emud.sock', 'SET\tslot_rotation\t1')
    # Video Driver for a bundled standalone whose info names its default:
    # Auto leaves the emulator's own setting, a choice arrives as NUUBOS_VIDEO.
    check('standalone video driver offered', 'video_supported=1\nvideo=\nvideo_default=vulkan\n'
          in cmd('emud.sock', 'GAME_SETTINGS\t%s\tpsp' % psp))
    # Auto shows the emulator's own setting (nuubos_video_setting).
    sacfg = base + '/appdata/ppsspp_standalone'
    os.makedirs(sacfg, exist_ok=True)
    open(sacfg + '/ppsspp.ini', 'w').write('[Graphics]\nGraphicsBackend = 0 (OPENGL)\n')
    check('standalone auto follows its own setting', 'video_default=gl\n'
          in cmd('emud.sock', 'GAME_SETTINGS\t%s\tpsp' % psp))
    os.remove(sacfg + '/ppsspp.ini')
    check('standalone auto: no NUUBOS_VIDEO', 'NUUBOS_VIDEO' not in open(t + '/sa-env').read())
    cmd('emud.sock', 'GAME_SET\t%s\tpsp\tvideo\tgl' % psp)
    os.remove(t + '/sa-env')
    cmd('emud.sock', 'LAUNCH\t%s\tnew' % psp); wait(lambda: os.path.exists(t + '/sa-env'))
    check('standalone gets the video driver', 'NUUBOS_VIDEO=gl\n' in open(t + '/sa-env').read())
    cmd('emud.sock', 'QUIT'); wait(lambda: 'state=idle' in cmd('emud.sock', 'STATUS'))
    cmd('emud.sock', 'GAME_SET\t%s\tpsp\tvideo\t' % psp)
    check('standalone not in the idle snapshot', 'standalone=0\n' in cmd('emud.sock', 'STATUS'))
    # Accuracy, 3D Resolution and Frameskip: in the environment when chosen
    # (no RetroArch options), what Auto gives from the info file.
    check('standalone auto frameskip from its info', 'frameskip_supported=1\nframeskip=\nframeskip_default=auto\n'
          in cmd('emud.sock', 'GAME_SETTINGS\t%s\tpsp' % psp))
    env = open(t + '/sa-env').read()
    check('standalone auto: no choices in the environment', 'NUUBOS_RESOLUTION' not in env
          and 'NUUBOS_FRAMESKIP' not in env and 'NUUBOS_ACCURACY' not in env and 'NUUBOS_LANGUAGE=en\n' in env)
    cmd('emud.sock', 'GAME_SET\t%s\tpsp\tresolution\t2x' % psp)
    cmd('emud.sock', 'GAME_SET\t%s\tpsp\tframeskip\tmax' % psp)
    os.remove(t + '/sa-env')
    cmd('emud.sock', 'LAUNCH\t%s\tnew' % psp); wait(lambda: os.path.exists(t + '/sa-env'))
    env = open(t + '/sa-env').read()
    check('standalone gets resolution and frameskip', 'NUUBOS_RESOLUTION=2x\n' in env and 'NUUBOS_FRAMESKIP=max\n' in env)
    check('standalone leaves the core options alone', '960x544' not in open(copts).read())
    cmd('emud.sock', 'QUIT'); wait(lambda: 'state=idle' in cmd('emud.sock', 'STATUS'))
    cmd('emud.sock', 'GAME_SET\t%s\tpsp\tresolution\t' % psp)
    cmd('emud.sock', 'GAME_SET\t%s\tpsp\tframeskip\t' % psp)
    cmd('emud.sock', 'GAME_SET\t%s\tpsp\tcore\t' % psp)

    # A state opens with the emulator that wrote it (Dreamcast, nightly 5):
    # both of the pair use the same folder.
    conf = open(emu_share + '/cores.conf').read()
    open(emu_share + '/cores.conf', 'w').write(conf.replace('dreamcast|flycast_nuubos',
                                                            'dreamcast|flycast_standalone,flycast_nuubos'))
    dcst = base + '/states/dreamcast'
    def dc_core(how, content, choice=''):
        if os.path.isdir(dcst): shutil.rmtree(dcst)
        os.makedirs(dcst)
        if content is not None: open(dcst + '/Taxi.state', 'wb').write(content)
        cmd('emud.sock', 'GAME_SET\t%s\tdreamcast\tcore\t%s' % (dc, choice))
        ok = cmd('emud.sock', 'LAUNCH\t%s%s' % (dc, how)).startswith('OK')
        ok = ok and wait(lambda: 'state=running' in cmd('emud.sock', 'STATUS'))
        st = cmd('emud.sock', 'STATUS')
        cmd('emud.sock', 'QUIT'); wait(lambda: 'state=idle' in cmd('emud.sock', 'STATUS'))
        return ok and [l[5:] for l in st.splitlines() if l.startswith('core=')][0] + ' ' + \
            [l[11:] for l in st.splitlines() if l.startswith('standalone=')][0]
    # (With RetroAchievements on, the default is the libretro core.)
    radir_conf = state + '/' + user + '/secrets/retroachievements.conf'
    ra_conf = open(radir_conf).read()
    check('dreamcast: achievements take the libretro core', dc_core('\tnew', None) == 'flycast_nuubos 0')
    open(radir_conf, 'w').write('ENABLED=0\n')
    own, old = b'FLYSAVE1' + b'x' * 64, b'RASTATE\x01' + b'x' * 64
    check('dreamcast: no state, the default', dc_core('', None) == 'flycast_standalone 1')
    check('dreamcast: its own state', dc_core('', own) == 'flycast_standalone 1')
    check('dreamcast: an old state opens in the core', dc_core('', old) == 'flycast_nuubos 0')
    check('dreamcast: an old state by its slot', dc_core('\tslot:0', old) == 'flycast_nuubos 0')
    check('dreamcast: a new start stays with the default', dc_core('\tnew', old) == 'flycast_standalone 1')
    check('dreamcast: core chosen, its state', dc_core('', old, 'flycast_nuubos') == 'flycast_nuubos 0')
    check('dreamcast: core chosen, the standalone\'s state', dc_core('', own, 'flycast_nuubos') == 'flycast_standalone 1')
    check('dreamcast: core chosen, new start', dc_core('\tnew', own, 'flycast_nuubos') == 'flycast_nuubos 0')
    # The standalone emulators' states, known by their format: shown with the
    # emulator's id (the two of the pair share the name), Resume keeps to the
    # emulator in use when it has one of its own.
    for f in os.listdir(dcst): os.remove(dcst + '/' + f)
    cmd('emud.sock', 'GAME_RESET\t' + dc)
    open(dcst + '/Taxi.state', 'wb').write(own); open(dcst + '/Taxi.state1', 'wb').write(ra_state('flycast_nuubos'))
    os.utime(dcst + '/Taxi.state', (time.time() - 90,) * 2)
    def dc_states():
        return [l.split('\t')[4:] for l in cmd('emud.sock', 'STATES\t' + dc).splitlines() if l.startswith('state=')]
    check('dreamcast: the core\'s state named for the standalone', dc_states() == [[], ['Flycast-nuubOS', '1']])
    def dc_launch(how=''):
        ok = cmd('emud.sock', 'LAUNCH\t%s%s' % (dc, how)).startswith('OK') and \
            wait(lambda: 'state=running' in cmd('emud.sock', 'STATUS'))
        core = ok and core_used(); stop(); return core
    check('dreamcast: resume stays with the standalone', dc_launch() == 'flycast_standalone')
    check('dreamcast: the core\'s state opens in the core', dc_launch('\tslot:1') == 'flycast_nuubos')
    cmd('emud.sock', 'GAME_SET\t%s\tdreamcast\tcore\tflycast_nuubos' % dc)
    check('dreamcast: the standalone\'s state named for the core', ['Flycast Standalone', '0'] in dc_states())
    check('dreamcast: and opens in the standalone', dc_launch('\tslot:0') == 'flycast_standalone')
    cmd('emud.sock', 'GAME_RESET\t' + dc)
    check('dreamcast rows of the standalone', 'accuracy_default=fast\n' in cmd('emud.sock', 'GAME_SETTINGS\t%s\tdreamcast' % dc)
          and 'frameskip_default=off\n' in cmd('emud.sock', 'GAME_SETTINGS\t%s\tdreamcast' % dc))
    cmd('emud.sock', 'GAME_SET\t%s\tdreamcast\taccuracy\taccurate' % dc)
    os.remove(t + '/sa-env')
    cmd('emud.sock', 'LAUNCH\t%s\tnew' % dc); wait(lambda: os.path.exists(t + '/sa-env'))
    check('standalone gets the accuracy', 'NUUBOS_ACCURACY=accurate\n' in open(t + '/sa-env').read())
    cmd('emud.sock', 'QUIT'); wait(lambda: 'state=idle' in cmd('emud.sock', 'STATUS'))
    cmd('emud.sock', 'GAME_RESET\t' + dc)
    open(radir_conf, 'w').write(ra_conf)
    open(emu_share + '/cores.conf', 'w').write(conf)
    # J2ME (FreeJ2ME-Plus): the MIDlet runtime jar lives in the image's
    # own system folder (the session's system_directory); saves go to the
    # system's save folder; the core has no save states; Phone Resolution
    # is Auto by default and can be overridden per game/system.
    j2 = [l for l in cmd('libraryd.sock', 'GAMES\tsystem:j2me').splitlines() if l.startswith('game=')]
    check('j2me scan finds the jar', len(j2) == 1)
    j2 = j2[0].split('=')[1].split('\t')[0]
    j2gs = cmd('emud.sock', 'GAME_SETTINGS\t%s\tj2me' % j2)
    check('j2me resolution offered (Auto)', 'resolution_supported=1\nresolution=\nresolution_default=auto\n' in j2gs)
    check('j2me rejects bad resolution', cmd('emud.sock', 'GAME_SET\t%s\tj2me\tresolution\t999x999' % j2).startswith('ERR')
          and cmd('emud.sock', 'GAME_SET\t%s\tj2me\tresolution\t2x' % j2).startswith('ERR'))
    check('j2me set resolution', cmd('emud.sock', 'GAME_SET\t%s\tj2me\tresolution\t360x640' % j2).startswith('OK')
          and 'resolution=360x640\n' in cmd('emud.sock', 'GAME_SETTINGS\t%s\tj2me' % j2))
    check('j2me launch', cmd('emud.sock', 'LAUNCH\t%s\tnew' % j2).startswith('OK')
          and wait(lambda: 'state=running' in cmd('emud.sock', 'STATUS')
                   and 'core=freej2me_plus\n' in cmd('emud.sock', 'STATUS')))
    check('j2me launched with FreeJ2ME-Plus and the jar',
          wait(lambda: os.path.exists(t + '/launched-core')
               and open(t + '/launched-core').read().strip().endswith('/freej2me_plus_libretro.so')
               and 'QA.jar' in open(t + '/args').read()))
    check('j2me resolution session core option',
          'freej2me_resolution = "360x640"\n' in open(copts).read())
    j2dir = 'system_directory = "%s/freej2me"' % emu_share
    wait(lambda: j2dir in open(t + '/last-session.cfg').read())
    sess = open(t + '/last-session.cfg').read()
    check('j2me runtime jar in its own system directory',
          os.path.exists(emu_share + '/freej2me/freej2me_plus-lr.jar')
          and j2dir in sess)
    check('j2me saves in the system save folder',
          ('savefile_directory = "%s/users/%s/saves/j2me"' % (ud, user)) in sess)
    check('j2me no save states: quit writes none and returns idle',
          cmd('emud.sock', 'QUIT').startswith('OK')
          and wait(lambda: 'state=idle' in cmd('emud.sock', 'STATUS'))
          and not os.listdir('%s/users/%s/states/j2me' % (ud, user)))
    check('j2me core option restored after session',
          'freej2me_resolution = "Auto"\n' in open(copts).read())
    check('j2me clear game resolution', cmd('emud.sock', 'GAME_SET\t%s\tj2me\tresolution\t' % j2).startswith('OK'))
    check('j2me system resolution', cmd('emud.sock', 'SYSTEM_SET\tj2me\tresolution\t480x800').startswith('OK')
          and 'resolution=480x800\n' in cmd('emud.sock', 'GAME_SETTINGS\t%s\tj2me' % j2)
          and 'system_resolution=480x800\n' in cmd('emud.sock', 'GAME_SETTINGS\t%s\tj2me' % j2))
    check('j2me launch inherits system resolution', cmd('emud.sock', 'LAUNCH\t%s\tnew' % j2).startswith('OK')
          and wait(lambda: 'state=running' in cmd('emud.sock', 'STATUS')
                   and 'freej2me_resolution = "480x800"\n' in open(copts).read()))
    check('j2me system resolution quit restores core option',
          cmd('emud.sock', 'QUIT').startswith('OK')
          and wait(lambda: 'state=idle' in cmd('emud.sock', 'STATUS'))
          and 'freej2me_resolution = "Auto"\n' in open(copts).read())
    check('j2me reset system resolution', cmd('emud.sock', 'SYSTEM_RESET\tj2me').startswith('OK')
          and 'system_resolution=\n' in cmd('emud.sock', 'GAME_SETTINGS\t%s\tj2me' % j2))
    # The runtime system_directory follows the core, even when another core
    # is chosen for a J2ME game.
    check('j2me other core chosen', cmd('emud.sock', 'GAME_SET\t%s\tj2me\tcore\tfceumm' % j2).startswith('OK'))
    check('j2me other core launch', cmd('emud.sock', 'LAUNCH\t%s\tnew' % j2).startswith('OK')
          and wait(lambda: 'state=running' in cmd('emud.sock', 'STATUS')
                   and 'core=fceumm\n' in cmd('emud.sock', 'STATUS')))
    check('other core on j2me keeps the BIOS system directory',
          wait(lambda: ('system_directory = "%s/bios"' % ud) in open(t + '/last-session.cfg').read()))
    check('j2me other core quit', cmd('emud.sock', 'QUIT').startswith('OK')
          and wait(lambda: 'state=idle' in cmd('emud.sock', 'STATUS')))
    check('j2me core override cleared', cmd('emud.sock', 'GAME_SET\t%s\tj2me\tcore\t' % j2).startswith('OK'))

    # A user emulator (nightly 4): /userdata/emulators/<id>/emulator.conf,
    # listed for its systems, launched by portsd (a fake one here) with
    # emud's folders; emud stays idle.
    os.makedirs(ud + '/emulators/myemu', exist_ok=True)
    open(ud + '/emulators/myemu/emulator.conf', 'w').write('NAME=My Emu\nSYSTEMS=psp n64\nEXEC=run.sh\n')
    os.makedirs(ud + '/emulators/noexec', exist_ok=True)
    open(ud + '/emulators/noexec/emulator.conf', 'w').write('NAME=No Exec\nSYSTEMS=psp\n')
    gs = cmd('emud.sock', 'GAME_SETTINGS\t%s\tpsp' % psp)
    check('user emulator listed for its system', 'cores=ppsspp_nuubos,ppsspp_standalone,user_myemu\n' in gs)
    check('user emulator name for the UI', 'core_name=user_myemu\tMy Emu\n' in gs)
    check('user emulator not listed for others', 'user_myemu' not in cmd('emud.sock', 'GAME_SETTINGS\t%s\tsnes' % game))
    check('user emulator chosen', cmd('emud.sock', 'GAME_SET\t%s\tpsp\tcore\tuser_myemu' % psp).startswith('OK'))
    check('user emulator refuses netplay', cmd('emud.sock', 'LAUNCH\t%s\tnew\thost' % psp) == 'ERR net\n')
    check('user emulator without portsd', cmd('emud.sock', 'LAUNCH\t%s\tnew' % psp) == 'ERR emulator\n')
    psrv = socket.socket(socket.AF_UNIX); psrv.bind(run + '/portsd.sock'); psrv.listen(4)
    got, answer, port = [], ['OK\n'], ['idle']
    def fake_portsd():
        while True:
            try:
                conn, _ = psrv.accept()
            except OSError:
                return
            q = conn.recv(8192).decode()
            if q == 'STATUS\n':
                conn.sendall(('state=%s\nsession=port\n' % port[0]).encode()); conn.close(); continue
            got.append(q)
            conn.sendall(answer[0].encode()); conn.close()
    threading.Thread(target=fake_portsd, daemon=True).start()
    r = cmd('emud.sock', 'LAUNCH\t%s\tnew' % psp)
    check('user emulator launch forwarded to portsd: ' + r.strip(), r.startswith('OK') and got)
    f = got[0].rstrip('\n').split('\t') if got else []
    # 8 fields: the last is the game's Video Driver, empty for an emulator
    # whose manifest has no VIDEO= (2026-12-22).
    check('LAUNCH_EMULATOR fields', len(f) == 8 and f[0] == 'LAUNCH_EMULATOR' and f[1] == 'myemu'
          and f[3] == 'psp' and f[4].endswith('/roms/psp/HomeBrew/EBOOT.PBP')
          and f[5] == base + '/saves/psp' and f[6].startswith(base + '/states/psp') and f[7] == '')
    check('user emulator: emud stays idle', 'state=idle' in cmd('emud.sock', 'STATUS'))
    answer[0] = 'ERR busy\n'
    check('portsd busy', cmd('emud.sock', 'LAUNCH\t%s\tnew' % psp) == 'ERR busy\n')
    answer[0] = 'ERR exec\n'
    check('portsd refusal', cmd('emud.sock', 'LAUNCH\t%s\tnew' % psp) == 'ERR emulator\n')
    # A port or an application on the screen: no game over it (2026-12-28).
    answer[0], port[0], n = 'OK\n', 'running', len(got)
    check('a port runs: launch refused', cmd('emud.sock', 'LAUNCH\t%s\tnew' % psp) == 'ERR busy\n' and len(got) == n)
    check('a port runs: the launch of any core refused', cmd('emud.sock', 'LAUNCH\t%s\tnew' % game) == 'ERR busy\n')
    port[0] = 'idle'
    psrv.close()
    cmd('emud.sock', 'GAME_SET\t%s\tpsp\tcore\t' % psp)

    # LAN discovery: a fake RetroArch host answering the broadcast.
    import struct
    host = socket.socket(socket.AF_INET, socket.SOCK_DGRAM)
    host.setsockopt(socket.SOL_SOCKET, socket.SO_REUSEADDR, 1)
    try:
        host.bind(('', 55435))
    except OSError:
        host = None
    if host:
        asked = []
        def answer():
            host.settimeout(3)
            try:
                q, addr = host.recvfrom(64)
            except OSError:
                return
            asked.append(addr)
            if q == struct.pack('!I', 0x52414E51):
                pkt = struct.pack('!IiiI', 0x52414E53, 0, 55435, 0) + b'bob'.ljust(32, b'\0') \
                    + b'Linux'.ljust(32, b'\0') + b'Mesen-S'.ljust(32, b'\0') + b'1'.ljust(32, b'\0') \
                    + b'1.22.2'.ljust(32, b'\0') + b'Mario.sfc'.ljust(256, b'\0') + b'N/A'.ljust(256, b'\0')
                host.sendto(pkt, addr)
        threading.Thread(target=answer, daemon=True).start()
        hosts = cmd('emud.sock', 'NETPLAY_HOSTS')
        if hosts.startswith('ERR network') or not asked:
            print('[SKIP] broadcasts do not come back on this machine: discovery not tested')
        else:
            check('host discovered', '\t55435\tbob\tMesen-S\tMario.sfc\t%s\tsnes\tmesen-s\t0\n' % game in hosts)
        host.close()

    # Native PICO-8 (EPIC-057): the user's own pico8_64 + pico8.dat in
    # /userdata/bios/pico-8, found at once; no states, cheats or netplay.
    os.makedirs(ud + '/roms/pico8', exist_ok=True)
    open(ud + '/roms/pico8/Native.p8.png', 'wb').write(b'\0' * 64)
    check('pico8 scan', cmd('libraryd.sock', 'SCAN').startswith('OK'))
    check('pico8 game catalogued', wait(lambda: any(l.startswith('game=') for l in cmd('libraryd.sock', 'GAMES\tsystem:pico8').splitlines())))
    p8 = [l for l in cmd('libraryd.sock', 'GAMES\tsystem:pico8').splitlines() if l.startswith('game=')][0].split('=')[1].split('\t')[0]
    gs = cmd('emud.sock', 'GAME_SETTINGS\t%s\tpico8' % p8)
    check('without files: FAKE-08 default, native not offered',
          'core=fake08_nuubos\n' in gs and 'cores=fake08_nuubos\n' in gs and 'pico8_native' not in gs)
    p8home = ud + '/users/' + user + '/appdata/pico8'
    p8saves = ud + '/users/' + user + '/saves/pico8'
    p8shots = ud + '/users/' + user + '/screenshots'
    os.makedirs(ud + '/bios/pico-8', exist_ok=True)
    open(ud + '/bios/pico-8/pico8.dat', 'wb').write(b'pico8 data')
    open(ud + '/bios/pico-8/pico8_64', 'w').write(r'''#!/usr/bin/env python3
import json, os, signal, sys, time
home = os.environ.get("HOME", "")
stop = False
def term(sig, frame):
    global stop
    stop = True
signal.signal(signal.SIGTERM, term)
info = {"pid": os.getpid(), "argv": sys.argv, "env": {k: os.environ.get(k, "") for k in
    ("PATH", "HOME", "XDG_RUNTIME_DIR", "WAYLAND_DISPLAY", "PIPEWIRE_RUNTIME_DIR", "LANG", "SDL_VIDEODRIVER", "SDL_AUDIODRIVER")}}
tmp = os.path.join(home, "pico8-run.json.tmp")
with open(tmp, "w") as f:
    json.dump(info, f)
os.replace(tmp, os.path.join(home, "pico8-run.json"))
while not stop:
    time.sleep(0.02)
sys.exit(0)
''')
    os.chmod(ud + '/bios/pico-8/pico8_64', 0o755)
    check('files make native available at once',
          wait(lambda: 'core=pico8_native\n' in cmd('emud.sock', 'GAME_SETTINGS\t%s\tpico8' % p8)
               and 'cores=pico8_native,fake08_nuubos\n' in cmd('emud.sock', 'GAME_SETTINGS\t%s\tpico8' % p8)))
    check('files make Splore appear', wait(lambda: 'app=pico8_splore\t' in cmd('libraryd.sock', 'STATUS')))
    # A fake inputd for the native session: PADKEY F6 writes a screenshot
    # as PICO-8's own screenshot key would.
    p8_input = []
    p8_srv = socket.socket(socket.AF_UNIX)
    p8_srv.bind(run + '/inputd.sock')
    p8_srv.listen(8)
    def p8_input_conn(conn):
        f = conn.makefile('rw')
        for line in f:
            p8_input.append(line.strip())
            if line.startswith(('GAMEPADS ON', 'SCREENSHOTS OWN', 'HOTKEYS', 'REMAP')):
                f.write('OK\n'); f.flush()
            elif line.startswith('PADKEY F6'):
                os.makedirs(p8shots, exist_ok=True)
                open(p8shots + '/pico8-000.png', 'wb').write(b'\x89PNG')
                f.write('OK\n'); f.flush()
    def p8_inputd():
        while True:
            try:
                conn, _ = p8_srv.accept()
            except OSError:
                return
            threading.Thread(target=p8_input_conn, args=(conn,), daemon=True).start()
    threading.Thread(target=p8_inputd, daemon=True).start()
    os.makedirs(ud + '/users/' + user + '/states/pico8', exist_ok=True)
    open(ud + '/users/' + user + '/states/pico8/Native.p8.state', 'w').write('old')
    cmd('emud.sock', 'SET\tretroarch_menu\t1')
    # Controls (Discord, 2026-12-29: "can't change controls on native pico 8").
    p8_remap = lambda: [l for l in p8_input if l.startswith('REMAP')][-1:]
    check('native controls set', cmd('emud.sock', 'SYSTEM_SET\tpico8\tremap_face_west\tmenu_confirm').startswith('OK')
          and cmd('emud.sock', 'GAME_SET\t%s\tpico8\tremap_face_north\tmenu_back' % p8).startswith('OK'))
    check('native launch', cmd('emud.sock', 'LAUNCH\t%s\tnew' % p8).startswith('OK'))
    check('native game gets its controls',
          wait(lambda: p8_remap() == ['REMAP face_north:menu_back,face_west:menu_confirm']))
    runinfo = p8home + '/pico8-run.json'
    check('native process started', wait(lambda: os.path.exists(runinfo)))
    st = cmd('emud.sock', 'STATUS')
    check('native snapshot', 'native=1\n' in st and 'core=pico8_native\n' in st and 'retroarch_menu=0\n' in st
          and 'state=running\n' in st)
    info = json.load(open(runinfo))
    check('native argv and environment',
          info['argv'][0].endswith('/pico8_64') and '-run' in info['argv'] and ud + '/roms/pico8/Native.p8.png' in info['argv']
          and p8saves + '/carts/' in info['argv'] and p8saves + '/cdata/' in info['argv'] and p8shots + '/' in info['argv']
          and info['env']['HOME'] == p8home and info['env']['SDL_VIDEODRIVER'] == 'wayland'
          and info['env']['SDL_AUDIODRIVER'] == 'alsa' and info['env']['WAYLAND_DISPLAY'] == 'wayland-0'
          and info['env']['PATH'].split(':')[0] == '/usr/libexec/nuubos-pico8')
    check('native dirs and controller mapping',
          os.path.isdir(p8saves + '/carts') and os.path.isdir(p8saves + '/cdata')
          and os.path.exists(p8home + '/.lexaloffle/pico-8/sdl_controllers.txt')
          and 'nuubOS Gamepad' in open(p8home + '/.lexaloffle/pico-8/sdl_controllers.txt').read())
    check('native got gamepads with stream keyboard', any(l == 'GAMEPADS ON guide' for l in p8_input))
    oldpid = info['pid']
    check('native pause', cmd('emud.sock', 'PAUSE') == 'OK\n')
    check('native suspended', wait(lambda: 'paused=1\n' in cmd('emud.sock', 'STATUS')
          and open('/proc/%d/stat' % oldpid).read().split()[2] == 'T'))
    check('native resume', cmd('emud.sock', 'RESUME') == 'OK\n'
          and wait(lambda: 'paused=0\n' in cmd('emud.sock', 'STATUS')
                   and open('/proc/%d/stat' % oldpid).read().split()[2] != 'T'))
    seen = len(notes)
    check('native screenshot accepted', cmd('emud.sock', 'SCREENSHOT').startswith('OK'))
    check('native screenshot key sent', wait(lambda: any(l == 'PADKEY F6' for l in p8_input)))
    check('native screenshot confirmed', wait(lambda: any('game.screenshot.saved' in n for n in notes[seen:])))
    check('native no save states', cmd('emud.sock', 'SAVE_STATE') == 'ERR native\n'
          and cmd('emud.sock', 'LOAD_STATE') == 'ERR native\n'
          and cmd('emud.sock', 'FAST_FORWARD') == 'ERR native\n'
          and cmd('emud.sock', 'ADVANCED') == 'ERR native\n')
    sts = cmd('emud.sock', 'STATES')
    check('native STATES hides old FAKE-08 states', 'native=1\n' in sts and 'state=' not in sts)
    check('native game STATES hides old states',
          'native=1\n' in cmd('emud.sock', 'STATES\t' + p8)
          and cmd('emud.sock', 'DELETE_STATE\t0\t' + p8) == 'ERR native\n')
    ch = cmd('emud.sock', 'CHEATS')
    check('native cheats refused', 'reason=native\n' in ch and 'available=0\n' in ch)
    check('native netplay refused', cmd('emud.sock', 'NETPLAY_HOST') == 'ERR native\n')
    check('native reset', cmd('emud.sock', 'RESET').startswith('OK'))
    check('native restarted with a new process', wait(lambda: json.load(open(runinfo))['pid'] != oldpid))
    newpid = json.load(open(runinfo))['pid']
    check('native quit', cmd('emud.sock', 'QUIT').startswith('OK'))
    check('native idle and no stale process', wait(lambda: 'state=idle' in cmd('emud.sock', 'STATUS'))
          and wait(lambda: not os.path.exists('/proc/%d' % newpid)))
    check('native sleep keeps the game', cmd('emud.sock', 'LAUNCH\t%s\tnew' % p8).startswith('OK')
          and wait(lambda: 'state=running' in cmd('emud.sock', 'STATUS'))
          and cmd('emud.sock', 'PRE_POWER\tsleep').startswith('OK')
          and 'state=running' in cmd('emud.sock', 'STATUS'))
    sleep_pid = json.load(open(runinfo))['pid']
    check('native restart quits it', cmd('emud.sock', 'PRE_POWER\trestart').startswith('OK')
          and wait(lambda: 'state=idle' in cmd('emud.sock', 'STATUS'))
          and wait(lambda: not os.path.exists('/proc/%d' % sleep_pid)))
    p8bbs = p8home + '/.lexaloffle/pico-8/bbs/carts'
    os.makedirs(p8bbs, exist_ok=True)
    def make_p8_png(path):
        import struct, zlib
        w, h = 160, 205
        rows = []
        for y in range(h):
            row = bytearray([0])
            for x in range(w):
                if 16 <= x < 144 and 24 <= y < 152:
                    row += bytes((x & 255, y & 255, (x + y) & 255, 255))
                else:
                    row += bytes((10, 20, 30, 255))
            rows.append(bytes(row))
        def chunk(tag, data):
            return (struct.pack('>I', len(data)) + tag + data
                    + struct.pack('>I', zlib.crc32(tag + data) & 0xffffffff))
        png = (b'\x89PNG\r\n\x1a\n'
               + chunk(b'IHDR', struct.pack('>IIBBBBB', w, h, 8, 6, 0, 0, 0))
               + chunk(b'IDAT', zlib.compress(b''.join(rows)))
               + chunk(b'IEND', b''))
        open(path, 'wb').write(png)
    def png_size(path):
        import struct
        b = open(path, 'rb').read(24)
        return struct.unpack('>II', b[16:24]) if b[:8] == b'\x89PNG\r\n\x1a\n' else None
    make_p8_png(p8bbs + '/SploreOld-501.p8.png')
    splore_png = open(p8bbs + '/SploreOld-501.p8.png', 'rb').read()
    make_p8_png(p8bbs + '/KeepCart-502.p8.png')
    open(p8bbs + '/notes.txt', 'w').write('not a cart')
    keep = ud + '/roms/pico8/KeepCart-502.p8.png'
    open(keep, 'wb').write(b'library-own')
    os.makedirs(ud + '/library/covers/pico8', exist_ok=True)
    keep_cover = ud + '/library/covers/pico8/KeepCart-502.p8.png'
    open(keep_cover, 'wb').write(b'custom-cover')
    cover_old = ud + '/library/covers/pico8/SploreOld-501.p8.png'
    check('splore launch', cmd('emud.sock', 'SPLORE').startswith('OK')
          and wait(lambda: 'state=running' in cmd('emud.sock', 'STATUS')))
    check('splore gets the controls of the system', wait(lambda: p8_remap() == ['REMAP face_west:menu_confirm']))
    check('splore process started', wait(lambda: '-splore' in json.load(open(runinfo))['argv']))
    check('splore start syncs cached carts to library',
          wait(lambda: os.path.exists(ud + '/roms/pico8/SploreOld-501.p8.png')
               and open(ud + '/roms/pico8/SploreOld-501.p8.png', 'rb').read() == splore_png))
    check('splore sync makes a label cover',
          wait(lambda: os.path.exists(cover_old) and png_size(cover_old) == (128, 128)))
    check('splore sync leaves library copy, cover and non-carts alone',
          open(keep, 'rb').read() == b'library-own'
          and open(keep_cover, 'rb').read() == b'custom-cover'
          and not os.path.exists(ud + '/roms/pico8/notes.txt'))
    check('splore start scan adds cart and cover to library',
          wait(lambda: 'SploreOld-501' in cmd('libraryd.sock', 'GAMES\tsystem:pico8')
               and ud + '/library/covers/pico8/SploreOld-501.p8.png' in cmd('libraryd.sock', 'GAMES\tsystem:pico8')))
    info = json.load(open(runinfo))
    st = cmd('emud.sock', 'STATUS')
    check('splore starts PICO-8 without a cart', '-splore' in info['argv'] and '-run' not in info['argv']
          and 'native=1\n' in st and 'game=\n' in st and 'system=pico8\n' in st)
    make_p8_png(p8bbs + '/SploreNew-503.p8.png')
    new_png = open(p8bbs + '/SploreNew-503.p8.png', 'rb').read()
    cover_new = ud + '/library/covers/pico8/SploreNew-503.p8.png'
    check('splore stop', cmd('emud.sock', 'QUIT').startswith('OK')
          and wait(lambda: 'state=idle' in cmd('emud.sock', 'STATUS'))
          and wait(lambda: not os.path.exists('/proc/%d' % info['pid'])))
    check('splore exit syncs new download to library',
          wait(lambda: os.path.exists(ud + '/roms/pico8/SploreNew-503.p8.png')
               and open(ud + '/roms/pico8/SploreNew-503.p8.png', 'rb').read() == new_png))
    check('splore exit makes a label cover for new download',
          wait(lambda: os.path.exists(cover_new) and png_size(cover_new) == (128, 128)))
    check('splore exit scan adds new download to library',
          wait(lambda: 'SploreNew-503' in cmd('libraryd.sock', 'GAMES\tsystem:pico8')
               and ud + '/library/covers/pico8/SploreNew-503.p8.png' in cmd('libraryd.sock', 'GAMES\tsystem:pico8')))
    os.unlink(ud + '/roms/pico8/SploreOld-501.p8.png')
    os.unlink(cover_new)
    check('splore reopen', cmd('emud.sock', 'SPLORE').startswith('OK')
          and wait(lambda: 'state=running' in cmd('emud.sock', 'STATUS')))
    check('splore does not re-add a deleted library cart',
          not os.path.exists(ud + '/roms/pico8/SploreOld-501.p8.png'))
    check('splore repairs a missing cover for a library cart',
          wait(lambda: os.path.exists(cover_new) and png_size(cover_new) == (128, 128)))
    check('splore second stop', cmd('emud.sock', 'QUIT').startswith('OK')
          and wait(lambda: 'state=idle' in cmd('emud.sock', 'STATUS')))
    p8_srv.close()
    # A console without a 3D GPU (minimal stack): the CPU driver, RGUI, no
    # shaders, the CRT and LCD Grid looks by name, no Video Driver row.
    def no_gpu(name):
        cmd('emud.sock', 'GAME_SET\t%s\tsnes\tfilter\t%s' % (game, name))
        ok = launch('new'); r = session(), args(), open(t + '/ra-filter').read().strip()
        cmd('emud.sock', 'QUIT'); wait(lambda: 'state=idle' in cmd('emud.sock', 'STATUS'))
        return r if ok else ('', '', 'not launched')
    check('with a GPU no CPU filter', no_gpu('crt')[2] == '')
    os.remove(t + '/render-node')
    sess, a, look = no_gpu('crt')
    check('no GPU: the CPU draws', 'video_driver = "wayland_shm"' in sess and 'menu_driver = "rgui"' in sess and '--set-shader  -L' in a)
    check('no GPU: CRT by the CPU', look == 'crt 0.25' or print(look))
    check('no GPU: LCD Grid by the CPU', no_gpu('grid')[2] == 'grid')
    check('no GPU: the sharp filter is the driver itself', no_gpu('sharp')[2] == '')
    check('no GPU: no Video Driver row', 'video_supported=0' in cmd('emud.sock', 'GAME_SETTINGS\t%s\tsnes' % game))
    cmd('emud.sock', 'GAME_SET\t%s\tsnes\tfilter\t' % game)
    open(t + '/render-node', 'w').close()
    os.unlink(run + '/inputd.sock')
    cmd('emud.sock', 'SET\tretroarch_menu\t0')
finally:
    for p in procs: p.terminate(); p.wait()
    ns.close()
check('core option update runs once', 'opt_a = "disabled"\n' in open(radir + '/retroarch-core-options.cfg').read())
if fails:
    print(open(t + '/emud.log').read())
print('[PASS] emud game settings' if not fails else '[FAIL] %d checks' % fails)
sys.exit(1 if fails else 0)
