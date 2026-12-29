"""sh.py NAME SECONDS COMMAND: runs a command in the guest's serial console; pic.py-like: @shot FILE via monitor"""
import socket,sys,time,os
os.chdir(os.path.expanduser("~/nuubos-diag/miniflip/full"))
n,t,c=sys.argv[1],float(sys.argv[2]),sys.argv[3]
if c.startswith("@"):
    s=socket.socket(socket.AF_UNIX); s.connect(n+".mon"); time.sleep(.3)
    s.sendall((c[1:]+"\n").encode()); time.sleep(t); print(s.recv(65536).decode(errors="replace")[-300:]); sys.exit()
s=socket.socket(socket.AF_UNIX); s.connect(n+".sock"); s.settimeout(.5)
s.sendall(b"\x03\n"); time.sleep(.5)
s.sendall((c+"; echo EN''D_$?\n").encode()); end=time.time()+t; b=b""
while time.time()<end and b"END_" not in b:
    try: b+=s.recv(65536)
    except socket.timeout: pass
print(b.decode(errors="replace").replace("\r",""))
