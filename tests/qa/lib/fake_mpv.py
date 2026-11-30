#!/usr/bin/env python3
"""A minimal mpv for the daemon sandbox (tests/qa): speaks mpv's JSON IPC on
the fd given by --input-ipc-client=fd://N, logs every command to
/run/qa-mpv.log and plays nothing. Emits what mediad needs: playback-restart,
property-change (pause, duration, media-title), end-file, replies with
request_id."""
import json, os, socket, sys, time

fd = next((int(a.split('fd://')[1]) for a in sys.argv if a.startswith('--input-ipc-client=fd://')), None)
if fd is None:
    sys.exit(2)
s = socket.socket(fileno=fd)
log = open('/run/qa-mpv.log', 'a', buffering=1)
log.write('ARGS ' + ' '.join(sys.argv[1:]) + '\n')
pause, pos = False, 0.0

def send(o):
    s.sendall((json.dumps(o) + '\n').encode())

def prop(name, data):
    send({'event': 'property-change', 'name': name, 'data': data})

buf = b''
while True:
    b = s.recv(65536)
    if not b:
        break
    buf += b
    while b'\n' in buf:
        line, buf = buf.split(b'\n', 1)
        try:
            msg = json.loads(line)
        except ValueError:
            continue
        cmd = msg.get('command')
        rid = msg.get('request_id', 0)
        log.write(json.dumps(cmd) + '\n')
        name = cmd[0] if isinstance(cmd, list) and cmd else (cmd.get('name') if isinstance(cmd, dict) else '')
        reply = {'request_id': rid, 'error': 'success'}
        if name == 'get_property' and cmd[1] == 'time-pos':
            reply['data'] = pos
        send(reply)
        if name == 'loadfile':
            pos = 0.0
            send({'event': 'start-file'})
            prop('media-title', os.path.basename(cmd[1]))
            prop('duration', 30.0)
            prop('pause', pause)
            send({'event': 'playback-restart'})
        elif name == 'set_property' and cmd[1] == 'pause':
            pause = bool(cmd[2]); prop('pause', pause)
        elif name == 'cycle' and cmd[1] == 'pause':
            pause = not pause; prop('pause', pause)
        elif name == 'seek':
            pos = float(cmd[1]) if (len(cmd) > 2 and cmd[2] == 'absolute') else max(0.0, pos + float(cmd[1]))
            send({'event': 'playback-restart'})
        elif name in ('quit', 'quit-watch-later'):
            send({'event': 'end-file', 'reason': 'quit'})
            sys.exit(0)
