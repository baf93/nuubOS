#!/usr/bin/env python3
"""D-BLUETOOTHD: nuubos-bluetoothd, unmodified, on a private bus with a fake
BlueZ (org.bluez: one adapter, one controller): a new pairing, the first
connection failing once, a paired controller connecting, one that is off, and
one that has forgotten the console (Reddit 2026-12-24: "works once, then never
again"): in pairing mode its stale record is dropped and it is paired again;
otherwise the record is NOT touched."""
import os, subprocess, sys, tempfile, threading, time
sys.path.insert(0, os.path.join(os.path.dirname(os.path.dirname(os.path.abspath(__file__))), 'lib'))
import sandbox  # noqa: E402
import dbus, dbus.service  # noqa: E402
from dbus.mainloop.glib import DBusGMainLoop  # noqa: E402
from gi.repository import GLib  # noqa: E402

FAILS = 0
def check(what, cond):
    global FAILS
    print(('ok   ' if cond else 'FAIL ') + what, flush=True)
    FAILS += 0 if cond else 1

OM, PROPS = 'org.freedesktop.DBus.ObjectManager', 'org.freedesktop.DBus.Properties'
ADAPTER, DEVICE = 'org.bluez.Adapter1', 'org.bluez.Device1'
HCI, PAD, ADDR = '/org/bluez/hci0', '/org/bluez/hci0/dev_AA_BB_CC_00_11_22', 'AA:BB:CC:00:11:22'
EIO = 'br-connection-create-socket'

class BluezError(dbus.DBusException):
    _dbus_error_name = 'org.bluez.Error.Failed'

class Bluez:
    """What the controller is like, and what was asked of BlueZ."""
    def __init__(self, bus):
        self.bus, self.calls = bus, []
        self.root, self.mgr, self.hci = Root(bus, '/', self), Agents(bus, '/org/bluez', self), Hci(bus, HCI, self)
        self.discovering, self.pad = False, None
        self.reset()

    def reset(self, paired=False, trusted=None, pairing_mode=False, forgot=False, off=False, fail_first=0, le=False, linger=False):
        if self.pad:
            self.drop()
        self.pairing_mode, self.forgot, self.off, self.fail_first, self.le, self.linger = pairing_mode, forgot, off, fail_first, le, linger
        self.props = None
        self.discovering = False
        self.hci.PropertiesChanged(ADAPTER, {'Discovering': False}, [])
        if paired or pairing_mode:
            self.add(paired, paired if trusted is None else trusted)
        self.calls.clear()

    def add(self, paired, trusted):
        self.props = {'Address': ADDR, 'Alias': 'QA Pad', 'Icon': 'input-gaming', 'Paired': paired, 'Connected': False, 'Trusted': trusted}
        if self.discovering and self.pairing_mode:
            self.props['RSSI'] = dbus.Int16(-50)
        self.pad = Pad(self.bus, PAD, self)
        self.root.InterfacesAdded(PAD, {DEVICE: dbus.Dictionary(self.props, signature='sv')})

    def drop(self):
        self.pad.remove_from_connection()
        self.pad, self.props = None, None
        self.root.InterfacesRemoved(PAD, [DEVICE])

    def set(self, **kw):
        self.props.update(kw)
        self.pad.PropertiesChanged(DEVICE, kw, [])

    def seen(self):  # an inquiry result
        if not self.discovering or not self.pairing_mode:
            return False
        if self.props is None:
            self.add(False, False)
        elif 'RSSI' not in self.props:
            self.set(RSSI=dbus.Int16(-50))
        return False

class Root(dbus.service.Object):
    def __init__(self, bus, path, b): super().__init__(bus, path); self.b = b
    @dbus.service.method(OM, out_signature='a{oa{sa{sv}}}')
    def GetManagedObjects(self):
        b = self.b
        out = {HCI: {ADAPTER: {'Address': '00:11:22:33:44:55', 'Powered': True, 'Discovering': b.discovering}}}
        if b.props:
            out[PAD] = {DEVICE: dbus.Dictionary(b.props, signature='sv')}
        return out
    @dbus.service.signal(OM, signature='oa{sa{sv}}')
    def InterfacesAdded(self, path, ifaces): pass
    @dbus.service.signal(OM, signature='oas')
    def InterfacesRemoved(self, path, ifaces): pass

class Agents(dbus.service.Object):
    def __init__(self, bus, path, b): super().__init__(bus, path); self.b = b
    @dbus.service.method('org.bluez.AgentManager1', in_signature='os', sender_keyword='who')
    def RegisterAgent(self, path, cap, who=None): self.b.agent = (who, path)
    @dbus.service.method('org.bluez.AgentManager1', in_signature='o')
    def RequestDefaultAgent(self, path): pass

class WithProps(dbus.service.Object):
    def __init__(self, bus, path, b): super().__init__(bus, path); self.b = b
    @dbus.service.signal(PROPS, signature='sa{sv}as')
    def PropertiesChanged(self, iface, changed, gone): pass

class Hci(WithProps):
    @dbus.service.method(ADAPTER)
    def StartDiscovery(self):
        self.b.calls.append('StartDiscovery'); self.b.discovering = True
        self.PropertiesChanged(ADAPTER, {'Discovering': True}, [])
        GLib.timeout_add(200, self.b.seen)
    @dbus.service.method(ADAPTER)
    def StopDiscovery(self):
        self.b.calls.append('StopDiscovery'); self.b.discovering = False
        self.PropertiesChanged(ADAPTER, {'Discovering': False}, [])
    @dbus.service.method(ADAPTER, in_signature='o')
    def RemoveDevice(self, path):
        self.b.calls.append('RemoveDevice'); self.b.drop()
        GLib.timeout_add(300, self.b.seen)

class Pad(WithProps):
    @dbus.service.method(PROPS, in_signature='ssv')
    def Set(self, iface, name, value):
        self.b.calls.append('%s=%s' % (name, bool(value))); self.b.set(**{str(name): value})
    @dbus.service.method(DEVICE, async_callbacks=('ok', 'err'))
    def Pair(self, ok, err):
        b = self.b; b.calls.append('Pair')
        # BlueZ asks the agent (the daemon itself) while Pair runs.
        def yes(*a): b.forgot = False; b.pairing_mode = False; b.set(Paired=True); ok()
        self.b.bus.get_object(*b.agent, introspect=False).RequestConfirmation(
            dbus.ObjectPath(PAD), dbus.UInt32(123456), dbus_interface='org.bluez.Agent1', reply_handler=yes, error_handler=err)
    @dbus.service.method(DEVICE, async_callbacks=('ok', 'err'))
    def Connect(self, ok, err):
        b = self.b; b.calls.append('Connect')
        def end():
            if b.off or b.forgot or b.fail_first > 0:
                b.fail_first -= 1
                if b.linger:  # the failed attempt's link goes down later
                    b.set(Connected=True)
                    GLib.timeout_add(700, lambda: b.set(Connected=False))
                err(BluezError('le-connection-abort-by-local' if b.le else EIO))
            else:
                b.set(Connected=True); ok()
            return False
        GLib.timeout_add(100, end)

def main():
    exe, error = sandbox.build('bluetoothd')
    if error:
        check('build: ' + error, False); return 1
    tmp = tempfile.mkdtemp(prefix='qa-bluetoothd-')
    addr = 'unix:path=%s/bus' % tmp
    busd = subprocess.Popen(['dbus-daemon', '--session', '--nofork', '--address=' + addr], stderr=subprocess.DEVNULL)
    daemon = None
    try:
        for _ in range(60):
            if os.path.exists(tmp + '/bus'): break
            time.sleep(0.05)
        DBusGMainLoop(set_as_default=True)
        dbus.mainloop.glib.threads_init()
        bus = dbus.bus.BusConnection(addr)
        name = dbus.service.BusName('org.bluez', bus)  # noqa: F841
        bluez = Bluez(bus)
        loop = GLib.MainLoop(); threading.Thread(target=loop.run, daemon=True).start()
        log = open(tmp + '/log', 'w')
        # No /state here: the On/Off choice is neither read nor written.
        daemon = subprocess.Popen([exe], env=dict(os.environ, DBUS_SYSTEM_BUS_ADDRESS=addr), stdout=log, stderr=log)

        def on_loop(f):
            done = threading.Event()
            GLib.idle_add(lambda: (f(), done.set()) and False)
            done.wait(5)

        def ask(method, *args, during=None):
            """gdbus from its own process: '' or the error."""
            t = time.time()
            p = subprocess.Popen(['gdbus', 'call', '--address', addr, '--dest', 'org.nuubOS.Bluetooth', '--object-path', '/org/nuubOS/Bluetooth',
                                  '--timeout', '90', '--method', 'org.nuubOS.Bluetooth1.' + method, *args], stdout=subprocess.PIPE, stderr=subprocess.STDOUT, text=True)
            if during: during()
            out = p.communicate()[0]
            return ('' if p.returncode == 0 else out), time.time() - t

        for _ in range(60):
            if not ask('GetSnapshot')[0]: break
            time.sleep(0.05)

        def case(**kw): on_loop(lambda: bluez.reset(**kw)); time.sleep(0.2)

        case(pairing_mode=True)
        e, _ = ask('PairAndConnect', ADDR)
        check('new controller: paired, trusted, connected %s' % bluez.calls, not e and bluez.calls == ['Pair', 'Trusted=True', 'Connect'])

        case(pairing_mode=True, fail_first=1)
        e, _ = ask('PairAndConnect', ADDR)
        check('first connection after the pairing fails once: tried again', not e and bluez.calls.count('Connect') == 2 and bluez.props['Connected'])

        case(pairing_mode=True, fail_first=9)
        e, _ = ask('PairAndConnect', ADDR)
        check('... only once more, then the error', 'ConnectFailed' in e and bluez.calls.count('Connect') == 2)

        case(paired=True)
        e, _ = ask('Connect', ADDR)
        check('paired controller: just connected', not e and bluez.calls == ['Connect'])

        for method in ('Connect', 'PairAndConnect'):
            case(paired=True, forgot=True, pairing_mode=True, linger=method == 'Connect')
            e, _ = ask(method, ADDR)
            check('%s, the controller forgot the console and is in pairing mode: paired again %s %s' % (method, bluez.calls, e.strip()),
                  not e and bluez.calls == ['Connect', 'StartDiscovery', 'RemoveDevice', 'StopDiscovery', 'Pair', 'Trusted=True', 'Connect']
                  and bluez.props['Connected'] and not bluez.discovering)

        case(paired=True, off=True)
        answered = []
        def meanwhile():
            time.sleep(1); answered.append(ask('GetSnapshot')); answered.append(ask('Connect', ADDR))
        e, t = ask('Connect', ADDR, during=meanwhile)
        check('controller off: said (%.0f s), its pairing kept' % t, 'NotInPairingMode' in e and 'RemoveDevice' not in bluez.calls
              and bluez.props['Paired'] and not bluez.discovering and t < 20)
        check('the daemon answers while it looks for it', answered[0][0] == '' and answered[0][1] < 1)
        check('a second request meanwhile is refused', 'already in progress' in answered[1][0])

        case(paired=True, off=True, pairing_mode=True, le=True)
        e, _ = ask('Connect', ADDR)
        check('Bluetooth LE without an authentication failure: its pairing kept', 'ConnectFailed' in e and 'RemoveDevice' not in bluez.calls)

        case(paired=True, off=True)
        e, t = ask('Connect', ADDR, during=lambda: (time.sleep(1.5), on_loop(lambda: bluez.set(Connected=True))))
        check('switched on meanwhile, it connects by itself: success', not e and t < 5 and not bluez.discovering)

        check('still running', daemon.poll() is None)
    finally:
        if daemon: daemon.terminate(); daemon.wait(3)
        busd.terminate()
        subprocess.run(['rm', '-rf', tmp])
    return 1 if FAILS else 0

if __name__ == '__main__':
    sys.exit(main())
