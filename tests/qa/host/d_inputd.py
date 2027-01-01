#!/usr/bin/env python3
"""D-INPUTD: nuubos-inputd in the host sandbox (no input devices: the logic
and its published state). Game pads belong to one connection and are
released when it closes (a crashed session never leaves them grabbed);
remap/hotkeys/padpress/F6 only for that owner; menu, settings, web and
terminal grabs; controller mapping stream; bindings reset. Real buttons and
the virtual pad are the console's (tests/platform H5)."""
# covers: daemon:inputd:*
import os, socket, sys, time
sys.path.insert(0, os.path.join(os.path.dirname(os.path.dirname(os.path.abspath(__file__))), 'lib'))
import sandbox  # noqa: E402

FAILS = 0
def check(what, cond):
    global FAILS
    print(('ok   ' if cond else 'FAIL ') + what)
    FAILS += 0 if cond else 1

def kv(text, key):
    v = [l.split('=', 1)[1] for l in text.splitlines() if l.startswith(key + '=')]
    return v[0] if v else None

class Conn:
    def __init__(self, d):
        self.s = socket.socket(socket.AF_UNIX)
        self.s.connect(d.sock_path())
        self.s.settimeout(0.4)
    def say(self, line):
        self.s.sendall((line + '\n').encode())
        try:
            return self.s.recv(4096).decode()
        except socket.timeout:
            return ''
    def close(self):
        self.s.close()

d = sandbox.Daemon('inputd')
try:
    d.start()
    st = lambda k: kv(d.cmd('STATUS'), k)
    check('STATUS: pads free, no grabs', st('gamepads') == '0' and st('menu_open') == '0' and st('web') == '0')
    other = Conn(d)
    check('REMAP refused to a connection that does not own the pads', other.say('REMAP a=b') != 'OK\n')
    check('HOTKEYS for Home, outside games', other.say('HOTKEYS screenshot=off') == 'OK\n'
          and other.say('HOTKEYS screenshot=l2') == 'OK\n')
    check('SCREENSHOTS OWN refused to a non-owner', other.say('SCREENSHOTS OWN') != 'OK\n')
    game = Conn(d)
    check('GAMEPADS ON', game.say('GAMEPADS ON') == 'OK\n' and st('gamepads') == '1')
    for l in ('REMAP a=b', 'REMAP', 'HOTKEYS menu', 'PADPRESS 1', 'PADKEY F6', 'SCREENSHOTS OWN'):
        check('%s by the owner' % l, game.say(l) == 'OK\n')
    other2 = Conn(d)
    check('MENUKEY refused to a non-owner', other2.say('MENUKEY game') != 'OK\n' and st('menu_key') == 'system')
    other2.close()
    check('MENUKEY game: the Menu button is the port\'s', game.say('MENUKEY game') == 'OK\n' and st('menu_key') == 'game')
    check('MENUKEY system', game.say('MENUKEY system') == 'OK\n' and st('menu_key') == 'system')
    game.say('MENUKEY game')
    game.close()
    time.sleep(0.3)
    check('the next session starts with the system\'s Menu button', st('menu_key') == 'system')
    check('pads released when the owner connection closes (crash safety)', st('gamepads') == '0')
    game = Conn(d)
    check('GAMEPADS ON guide', game.say('GAMEPADS ON guide') == 'OK\n' and st('gamepads') == '1')
    check('GAMEPADS OFF', game.say('GAMEPADS OFF') == 'OK\n' and st('gamepads') == '0')
    ui = Conn(d)
    check('MENU OPEN', ui.say('MENU OPEN') == 'OK\n' and st('menu_open') == '1')
    check('MENU CLOSE', ui.say('MENU CLOSE') == 'OK\n' and st('menu_open') == '0')
    check('SETTINGS OPEN', ui.say('SETTINGS OPEN') == 'OK\n' and st('settings_open') == '1')
    check('SETTINGS CLOSE', ui.say('SETTINGS CLOSE') == 'OK\n' and st('settings_open') == '0')
    term = Conn(d)
    check('TERMINAL ON (keyboard to the terminal)', term.say('TERMINAL ON') == 'OK\n' and st('web') == '1')
    check('TERMINAL OFF', term.say('TERMINAL OFF') == 'OK\n' and st('web') == '0')
    check('WEB ON', term.say('WEB ON') == 'OK\n' and st('web') == '1')
    term.close()
    time.sleep(0.3)
    check('web grab released when its connection closes', st('web') == '0')
    ctl = Conn(d)
    check('PADMAP stream (BEGIN/entries/END) is silent', ctl.say('PADMAP BEGIN') == '' and ctl.say('PADMAP qa') == '' and ctl.say('PADMAP END') == '')
    check('BIND RESET', ctl.say('BIND RESET') == 'OK\n')
    for c in (other, ui, ctl):
        c.close()
    check('SUBSCRIBE answers the protocol', d.cmd('SUBSCRIBE', timeout=1).startswith('OK protocol=1'))
    check('BIND GET quick_menu', d.cmd('BIND GET quick_menu') == '316\n')
    check('BIND SET quick_menu 317', d.cmd('BIND SET quick_menu 317') == 'OK\n' and d.cmd('BIND GET quick_menu') == '317\n' and st('quick_menu') == '317')
    check('BIND SET unknown action refused', d.cmd('BIND SET qa 1').startswith('ERR invalid'))
    d.restart()
    check('binding persisted across a restart', d.cmd('BIND GET quick_menu') == '317\n')
    check('BIND RESET back to the image default', d.cmd('BIND RESET') == 'OK\n' and d.cmd('BIND GET quick_menu') == '316\n')
    check('still running', d.alive())
finally:
    d.stop()
sys.exit(1 if FAILS else 0)
