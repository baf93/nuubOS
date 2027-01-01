# title: A real port session: sandboxed (no /userdata, no /state), mount helper bind/umount, pause, resume, quit; port removed after
# level: rc
# layer: D
# timeout: 600
# covers: system:ports system:glx daemon:portsd:PM_INSTALL daemon:portsd:SQUASHFS daemon:portsd:LAUNCH_GAME daemon:portsd:OPEN daemon:portsd:LAUNCH daemon:portsd:PAUSE daemon:portsd:RESUME daemon:portsd:QUIT daemon:portsd:BIND daemon:portsd:UMOUNT
qa_require_idle
root="$(remote 'nuubos-libraryctl status' | kv ports_root)"; root="${root:-/userdata/roms/ports}"
qa_log "ports folder $root"
remote 'grep -v "^#" /userdata/library/catalog.tsv' | sort > "$QA_RUN/port.catalog.before"
w() { for _ in $(seq 1 "$3"); do [ "$(remote 'nuubos-portsctl status' | kv "$1")" = "$2" ] && return 0; sleep 1; done; return 1; }
# portsd gives a session (and the PortMaster removal) an (empty) home in
# <ports>/.nuubos: when the user had none, it goes too.
had_home=0; remote "[ -e '$root/.nuubos' ]" && had_home=1
# Ports run through PortMaster: install it for the test when absent (the
# real download from its official source), remove it after.
if [ "$(remote 'nuubos-portsctl status' | kv portmaster)" != installed ]; then
    qa_restore "nuubos-portsctl status | grep -q '^portmaster=installed' && { nuubos-portsctl portmaster remove; sleep 5; nuubos-libraryctl scan; }; [ $had_home = 1 ] || rm -rf '$root/.nuubos'; true"
    qa_touched "PortMaster installed for the test, removed after"
    check "PortMaster install starts" bash -c "remote 'nuubos-portsctl portmaster install' | grep -q '^OK'"
    check "PortMaster installed (real download)" w portmaster installed 300
    qa_log "PortMaster $(remote 'nuubos-portsctl status' | kv portmaster_version)"
fi
# A scanned port stays in the catalog as unavailable when its file goes
# (scans never delete): its entry is removed with the official delete first.
cleanup="rm -rf '$root/QA Port Test.sh' '$root/qa-port'; [ $had_home = 1 ] || rm -rf '$root/.nuubos'; nuubos-libraryctl scan; i=0; while [ \$i -lt 60 ] && nuubos-libraryctl status | grep -q '^scanning=1'; do sleep 1; i=\$((i+1)); done; for id in \$(grep -F 'QA Port Test.sh' /userdata/library/catalog.tsv | cut -f1); do nuubos-libraryctl delete \$id confirm; done"
qa_restore "$cleanup"
qa_touched "test port 'QA Port Test.sh' in $root, removed after (catalog compared)"
remote "mkdir -p '$root/qa-port/a' '$root/qa-port/b' && echo qa > '$root/qa-port/a/file' && cat > '$root/QA Port Test.sh'" <<'PORT'
#!/bin/bash
# nuubOS QA test port: proves the sandbox, the mount helper, then waits.
# GAMEDIR=/$directory/ports/qa-port (portsd reads the folder from it: the
# copy of libX11 in x11/ makes this an X11 port, so Xwayland starts)
d=/roms/ports/qa-port
{ echo "ran=1"
  [ -e /userdata/library ] && echo "userdata=visible" || echo "userdata=hidden"
  [ -e /state/remote/credential ] && echo "state=visible" || echo "state=hidden"
  echo "uid=$(id -u)"
  mount --bind "$d/a" "$d/b" && [ -e "$d/b/file" ] && echo "bind=ok" || echo "bind=failed"
  umount "$d/b" && [ ! -e "$d/b/file" ] && echo "umount=ok" || echo "umount=failed"
  mkdir -p "$d/rt"
  mount "$d/rt.squashfs" "$d/rt" && grep -q 'qa squashfs ok' "$d/rt/hello.txt" && echo "squashfs=ok" || echo "squashfs=failed"
  umount "$d/rt"
  # bash-env.sh (docs/dev/gl-shim.md): the GL shim preloaded once, and the
  # late launcher exports of EGL_PLATFORM refused (readonly, no value).
  case ":$LD_PRELOAD:" in *libgl_nuubos_shim.so*) echo "preload=shim" ;; *) echo "preload=none" ;; esac
  ( export EGL_PLATFORM=surfaceless ) 2>/dev/null && echo "egl_platform=writable" || echo "egl_platform=pinned"
  # PortMaster's device_info runs libc itself for CFW_GLIBC: with the shim
  # preloaded it aborted ("aborting" became the glibc version).
  # Two ports that did not start (Discord crathiin, 2026-12-25): a launcher
  # that empties WAYLAND_DISPLAY, and Godot 4.7 without a compose table.
  echo "wl=$(WAYLAND_DISPLAY= DISPLAY= python3 -c 'import os; print(os.environ["WAYLAND_DISPLAY"])')"
  echo "compose=$(python3 -c 'import ctypes as c
x = c.CDLL("libxkbcommon.so.0"); x.xkb_context_new.restype = x.xkb_compose_table_new_from_locale.restype = c.c_void_p
print(int(bool(x.xkb_compose_table_new_from_locale(c.c_void_p(x.xkb_context_new(0)), b"C.UTF-8", 0))))' 2>/dev/null)"
  echo "glibc=$(/lib/libc.so.6 2>&1 | head -n 1 | awk '{print $NF}')"
  # PipeWire's pulse server for libpulse clients, in the sandbox's runtime dir.
  [ -S /run/user/pulse/native ] && echo "pulse=ok" || echo "pulse=missing"
  # The 64-bit compatibility libraries, found by name through the sandbox's
  # loader cache (nuubos-ports-compat).
  python3 -I -c 'import ctypes; ctypes.CDLL("libpulse-simple.so.0"); ctypes.CDLL("libFLAC.so.8")' 2>/dev/null &&
    echo "compat=ok" || echo "compat=missing"
  # X11-only ports: Xwayland started by portsd, DISPLAY set, a client connects.
  python3 -I -c 'import ctypes; x = ctypes.CDLL("libX11.so.6"); x.XOpenDisplay.restype = ctypes.c_void_p; assert x.XOpenDisplay(None)' 2>/dev/null &&
    echo "x11=ok display=$DISPLAY" || echo "x11=missing display=$DISPLAY"
  # GLX on EGL (gl-shim.md "GLX"): a GLX context on an X window, cleared red,
  # swapped (pbuffer -> XPutImage), read back through X. Twice: through
  # libGL.so.1, and through glvnd's split libGLX.so.0 + libOpenGL.so.0 the
  # Ubuntu-built ports link (the shim's too, not the compat set's glvnd
  # that dispatched to no vendor library: 2026-12-17).
  probe="$(cat <<'PY'
import ctypes as c, sys
key, glx_lib, gl_lib = sys.argv[1:4]
x = c.CDLL("libX11.so.6"); glx = c.CDLL(glx_lib); gl = c.CDLL(gl_lib)
V = c.c_void_p
for f, r, a in (("XOpenDisplay", V, [V]), ("XDefaultRootWindow", c.c_ulong, [V]),
                ("XCreateSimpleWindow", c.c_ulong, [V, c.c_ulong, c.c_int, c.c_int, c.c_uint, c.c_uint, c.c_uint, c.c_ulong, c.c_ulong]),
                ("XMapWindow", c.c_int, [V, c.c_ulong]), ("XSync", c.c_int, [V, c.c_int]),
                ("XGetImage", V, [V, c.c_ulong, c.c_int, c.c_int, c.c_uint, c.c_uint, c.c_ulong, c.c_int]),
                ("XGetPixel", c.c_ulong, [V, c.c_int, c.c_int])):
    getattr(x, f).restype = r; getattr(x, f).argtypes = a
for lib, f, r, a in ((glx, "glXChooseVisual", V, [V, c.c_int, V]), (glx, "glXCreateContext", V, [V, V, V, c.c_int]),
                     (glx, "glXMakeCurrent", c.c_int, [V, c.c_ulong, V]), (glx, "glXSwapBuffers", None, [V, c.c_ulong]),
                     (gl, "glClearColor", None, [c.c_float] * 4), (gl, "glClear", None, [c.c_uint])):
    getattr(lib, f).restype = r; getattr(lib, f).argtypes = a
d = x.XOpenDisplay(None)
vi = glx.glXChooseVisual(d, 0, (c.c_int * 3)(4, 5, 0))
w = x.XCreateSimpleWindow(d, x.XDefaultRootWindow(d), 0, 0, 64, 64, 0, 0, 0)
x.XMapWindow(d, w); x.XSync(d, 0)
ctx = glx.glXCreateContext(d, vi, None, 1)
ok = bool(vi and ctx and glx.glXMakeCurrent(d, w, ctx))
gl.glClearColor(1.0, 0.0, 0.0, 1.0); gl.glClear(0x4000); glx.glXSwapBuffers(d, w); x.XSync(d, 0)
img = x.XGetImage(d, w, 0, 0, 64, 64, 0xffffffff, 2)
px = x.XGetPixel(img, 32, 32) & 0xffffff if img else 0
print("%s=%s pixel=%06x" % (key, "ok" if ok and px == 0xff0000 else "wrong", px))
PY
)"
  python3 -I -c "$probe" glx libGL.so.1 libGL.so.1 2>/dev/null || echo "glx=failed"
  python3 -I -c "$probe" glvnd libGLX.so.0 libOpenGL.so.0 2>/dev/null || echo "glvnd=failed"
  # A bundled gl4es folder first in LD_LIBRARY_PATH (libgl_default.txt): the
  # shim's redirect of gl4es's libEGL must load Mesa's, not gl4es's again
  # (doukutsu-rs overflowed its stack, 2026-12-12).
  LD_LIBRARY_PATH="$d/gl4es.aarch64" python3 -I -c 'import ctypes; ctypes.CDLL("'"$d"'/gl4es.aarch64/libEGL.so.1"); m = open("/proc/self/maps").read(); print("egl_redirect=" + ("mesa" if "/usr/lib/libEGL.so.1" in m and "gl4es" not in m else "gl4es"))' 2>/dev/null ||
    echo "egl_redirect=failed"
  # SDL2 loaded for itself only, as Python does for its modules (Pyxel ports):
  # GL functions the shim does not wrap were "not loaded" (Megaball, 2026-12-25).
  LD_PRELOAD=libgl_nuubos_shim.so SDL_VIDEODRIVER=wayland python3 -I -c '
import ctypes as c
s = c.CDLL("libSDL2-2.0.so.0", mode=2)
s.SDL_CreateWindow.restype = s.SDL_GL_CreateContext.restype = c.c_void_p
s.SDL_CreateWindow.argtypes = [c.c_char_p] + [c.c_int] * 4 + [c.c_uint32]; s.SDL_GL_CreateContext.argtypes = [c.c_void_p]
s.SDL_Init(32); s.SDL_GL_SetAttribute(21, 4); s.SDL_GL_SetAttribute(17, 2)
s.SDL_GL_CreateContext(s.SDL_CreateWindow(b"qa", 0, 0, 64, 64, 2))
g = c.CDLL("libgl_nuubos_shim.so").SDL_GL_GetProcAddress; g.restype = c.c_void_p; g.argtypes = [c.c_char_p]
print("sdl_local=" + ("ok" if g(b"glUniform2f") else "missing"))' 2>/dev/null || echo "sdl_local=failed"
  printf 'runtime="pyxel_2.2.8_python_3.11"\necho ${NUUBOS_SHIM_DESKTOP_GL:-unset}\n' > "$d/pyxel.sh"
  [ "$(BASH_ENV=/usr/lib/nuubos/ports/bash-env.sh bash "$d/pyxel.sh")" = "0" ] && echo "pyxel_quirk=ok" || echo "pyxel_quirk=missing"
  # Pocket Native started as a port: nuubOS's Vulkan answers only when asked
  # to ("Vulkan failed to start", Discord 2027-01-01); other ports stay without.
  mkdir -p "$d/engine" && cp /bin/true "$d/engine/pocket-native" && echo 'echo ${PAN_I_WANT_A_BROKEN_VULKAN_DRIVER:-unset}' | tee "$d/engine/run" > "$d/other.sh"
  echo "pn_vulkan=$(BASH_ENV=/usr/lib/nuubos/ports/bash-env.sh bash "$d/engine/run")/$(BASH_ENV=/usr/lib/nuubos/ports/bash-env.sh bash "$d/other.sh")"
  # Shim quirk: doukutsu-rs keeps the gl4es redirect without the desktop GL identity.
  [ "$(BASH_ENV=/usr/lib/nuubos/ports/bash-env.sh bash "$d/Doukutsu-rs.sh")" = "0" ] && echo "douk_quirk=ok" || echo "douk_quirk=missing"
} > "$d/result" 2>&1
sleep 120
PORT
remote "chmod +x '$root/QA Port Test.sh' && mkdir -p '$root/qa-port/x11' && cp /usr/lib/nuubos/xwayland/libX11.so.6 '$root/qa-port/x11/libX11.so.6'"
remote "mkdir -p '$root/qa-port/gl4es.aarch64' && cp /usr/lib/libz.so.1 '$root/qa-port/gl4es.aarch64/libEGL.so.1' && printf 'echo \${NUUBOS_SHIM_DESKTOP_GL:-unset}\n' > '$root/qa-port/Doukutsu-rs.sh'"
remote "cat > '$root/qa-port/rt.squashfs'" < "$REPO/.cache/nuubos/qa-port.squashfs"
out="$(remote "nuubos-portsctl launch 'QA Port Test.sh'")"
check "launch ($out)" grep -q '^OK' <<<"$out"
check "session running" w state running 15
for _ in $(seq 1 30); do remote "[ -s '$root/qa-port/result' ] && grep -q douk_quirk= '$root/qa-port/result'" && break; sleep 1; done
res="$(remote "cat '$root/qa-port/result' 2>/dev/null")"
qa_log "$(tr '\n' ' ' <<<"$res")"
check "port ran" grep -q '^ran=1' <<<"$res"
check "sandbox hides /userdata" grep -q '^userdata=hidden' <<<"$res"
check "sandbox hides /state (credentials)" grep -q '^state=hidden' <<<"$res"
check "mount helper: bind inside the ports folder" grep -q '^bind=ok' <<<"$res"
check "mount helper: umount" grep -q '^umount=ok' <<<"$res"
check "mount helper: squashfs image (read-only runtime)" grep -q '^squashfs=ok' <<<"$res"
check "GL shim preloaded in the game session (bash-env.sh)" grep -q '^preload=shim' <<<"$res"
check "EGL_PLATFORM pinned against late launcher exports" grep -q '^egl_platform=pinned' <<<"$res"
check "an emptied WAYLAND_DISPLAY comes back (GLFW ports)" grep -qx "wl=wayland-0" <<<"$res"
check "a compose table exists (Godot 4.6 and later)" grep -qx "compose=1" <<<"$res"
check "libc runs under the GL shim (PortMaster CFW_GLIBC)" grep -q "^glibc=2\\.[0-9]" <<<"$res"
check "pulse server socket in the session" grep -q '^pulse=ok' <<<"$res"
check "compatibility libraries load by name (ld.so.cache)" grep -q '^compat=ok' <<<"$res"
check "X11 port: Xwayland display reachable" grep -q '^x11=ok' <<<"$res"
check "X11 port: GLX on EGL draws into an X window ($(grep -o '^glx=.*' <<<"$res"))" grep -q '^glx=ok' <<<"$res"
check "X11 port: GLX through glvnd's libGLX.so.0 + libOpenGL.so.0 ($(grep -o '^glvnd=.*' <<<"$res"))" grep -q '^glvnd=ok' <<<"$res"
check "GL shim: gl4es libEGL redirected to Mesa's, not found again in LD_LIBRARY_PATH" grep -q '^egl_redirect=mesa' <<<"$res"
check "GL shim: doukutsu-rs without the desktop GL identity (bash-env.sh)" grep -q '^douk_quirk=ok' <<<"$res"
check "GL shim: SDL2 loaded for itself only still gives its GL functions ($(grep -o '^sdl_local=.*' <<<"$res"))" grep -q '^sdl_local=ok' <<<"$res"
check "Pocket Native as a port gets nuubOS's Vulkan, other ports do not ($(grep -o '^pn_vulkan=.*' <<<"$res"))" grep -qx "pn_vulkan=1/unset" <<<"$res"
check "GL shim: Pyxel ports without the desktop GL identity (bash-env.sh)" grep -q '^pyxel_quirk=ok' <<<"$res"
remote 'nuubos-portsctl pause' >/dev/null;  check "pause (cgroup frozen)" w paused 1 5
remote 'nuubos-portsctl resume' >/dev/null; check "resume" w paused 0 5
remote 'nuubos-portsctl quit' >/dev/null;   check "quit, back to idle" w state idle 15
# The port as a library game (Home), then PortMaster's own interface.
remote 'nuubos-libraryctl scan' >/dev/null
for _ in $(seq 1 60); do [ "$(remote 'nuubos-libraryctl status' | kv scanning)" = 0 ] && break; sleep 1; done
pid="$(remote 'grep -v "^#" /userdata/library/catalog.tsv' | awk -F'\t' '$2=="ports" && $3 ~ /QA Port Test/ && $NF==1 {print $1; exit}')"
check "test port in the library (ports)" test -n "$pid"
if [ -n "$pid" ]; then
    check "launch-game" bash -c "remote 'nuubos-portsctl launch-game $pid' | grep -q '^OK'"
    check "session of the game running" w session_game "$pid" 15
    remote 'nuubos-portsctl quit' >/dev/null; check "quit, idle" w state idle 15
fi
# A catalogue source cut short (json.dump stopped half way) is given back
# its header so that PortMaster downloads it again (the CubeXX lost its
# main catalogue that way on 2026-11-09). A test source of its own, with an
# address that answers nothing.
cfg="$root/PortMaster/config"
qa_restore "rm -rf '$cfg/099_qa.source.json' '$cfg/.099_qa.source.json.tmp' '$cfg/images_qacut'; true"
remote "cat > '$cfg/099_qa.source.json'" <<'SRC'
{
    "prefix": "qacut",
    "api": "PortMasterV3",
    "name": "QA cut source",
    "url": "http://127.0.0.1:9/ports.json",
    "last_checked": "2026-11-09T10:00:00.000000",
    "version": 4,
    "data": {
        "ports": [
            "qa.zip",
SRC
check "PortMaster interface opens" bash -c "remote 'nuubos-portsctl open' | grep -q '^OK'"
source_whole() {
    remote "python3 -c 'import json,sys; sys.exit(json.load(open(sys.argv[1])).get(\"prefix\") != \"qacut\")' '$cfg/099_qa.source.json'"
}
check "a catalogue source cut short gets its header back, to be downloaded again" source_whole
check "PortMaster session running" w state running 20
# 32-bit-only ports are listed only when the interface sees the 32-bit
# loader (harbourmaster: /lib/ld-linux-armhf.so.3; Shovel Knight and AM2R
# were hidden, Discord 2026-12-18). Its target is looked at: the link is
# absolute, /proc/PID/root would resolve it on the host.
if [ "$(remote 'nuubos-portsctl status' | kv armhf)" = installed ]; then
    check "PortMaster interface sees the 32-bit loader" bash -c "remote 'for i in \$(seq 1 20); do p=\$(pgrep -f -n \"[p]ugwash|[h]arbourmaster\"); [ -n \"\$p\" ] && [ -e /proc/\$p/root/usr/lib/arm-linux-gnueabihf/ld-linux-armhf.so.3 ] && exit 0; sleep 1; done; exit 1'"
fi
# What is on the screen, not only the session (1.1, PR #56: labwc puts port
# windows in fullscreen; a fixed-size SDL window forced to the screen size
# can lose its surface and stay black, rc.xml 2026-10-27).
if [[ " $QA_HAVE " == *" drm-grab "* ]]; then
    # Up to 20 s: a cold first start (loader cache just rebuilt) took over 8.
    r="$(ui_shot_until pm-ui 20 ui_shot_check pm-ui)"; check "PortMaster interface drawn (not black): $r" test $? = 0
    qa_log "PortMaster window: $(remote 'cat /run/nuubos/labwc.log 2>/dev/null | grep -i -E "fullscreen|nuubos-port" | tail -2' | tr '\n' ' ')"
fi
# harbourmaster writes a catalogue it downloads in place (not atomic): a
# quit in the middle cuts it short. The sources it is still fetching are
# waited for (up to 60 s), so the test never leaves the real catalogue cut
# (it did on 2026-12-19, closing after 10 s).
sources_whole() {
    remote "for i in \$(seq 1 60); do python3 -c 'import json,glob,sys
for f in glob.glob(sys.argv[1] + \"/[0-9]*.source.json\"):
    d = json.load(open(f))
    if d.get(\"prefix\") != \"qacut\" and not d.get(\"last_checked\"): sys.exit(1)' '$cfg' 2>/dev/null && exit 0; sleep 1; done; exit 1"
}
check "PortMaster's catalogue sources whole before closing" sources_whole
remote 'nuubos-portsctl quit' >/dev/null; check "PortMaster closed" w state idle 20
sleep 2
remote "$cleanup" >/dev/null
remote 'grep -v "^#" /userdata/library/catalog.tsv' | sort > "$QA_RUN/port.catalog.after"
check "catalog identical after removing the test port" diff -q "$QA_RUN/port.catalog.before" "$QA_RUN/port.catalog.after"
check "no test files left in the ports folder" bash -c "remote \"[ ! -e '$root/QA Port Test.sh' ] && [ ! -e '$root/qa-port' ] && { [ $had_home = 1 ] || [ ! -e '$root/.nuubos' ]; }\""
qa_done
