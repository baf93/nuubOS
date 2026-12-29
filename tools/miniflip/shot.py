import socket,time,sys
s=socket.socket(socket.AF_UNIX);s.connect(f'win/{sys.argv[1]}.sock');time.sleep(.3)
for c in sys.argv[2:]: s.send(c.encode()+b'\n'); time.sleep(.8)
s.send(b'screendump show.ppm\n');time.sleep(1.5)
