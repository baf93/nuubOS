#!/usr/bin/env python3
"""exec-rom.py BIOS_H OUT: the Vectrex's executive ROM as a file, from the copy inside vecx.

arqCLSC reads exec_rom.bin in the system folder; its owners allow free copies.
"""
import re, sys, zlib

text = re.sub(r'/\*.*?\*/|//[^\n]*', '', open(sys.argv[1], encoding='latin-1').read(), flags=re.S)
data = bytes(int(x, 16) for x in re.findall(r'0x([0-9a-fA-F]{1,2})\b', text))[:0x2000]
if len(data) != 0x2000 or zlib.crc32(data) != 0xBA13FB57:
    sys.exit('not the executive ROM: %d bytes, %08x' % (len(data), zlib.crc32(data)))
open(sys.argv[2], 'wb').write(data)
