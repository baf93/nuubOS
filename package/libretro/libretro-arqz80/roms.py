#!/usr/bin/env python3
"""roms.py OUT FUSE CAP32: the ROMs arqZ80 reads from the system folder, as files.

nuubOS has them already inside Fuse and Caprice32 (Amstrad allows their
distribution with emulators). Each is checked by its CRC.
"""
import os, re, sys, zlib

out, fuse, cap32 = sys.argv[1:]
SPECTRUM = {'48': 0xDDEE531F, '128-0': 0xE76799D2, '128-1': 0xB96A36BE, 'plus2-0': 0x5D2E8C66,
            'plus2-1': 0x98B1320B, 'plus3-0': 0x17373DA2, 'plus3-1': 0xF1D1D99E,
            'plus3-2': 0x3DBF351D, 'plus3-3': 0x04448EAA}

CPC = {'cpc464': ('464.h', 0x40852F25), 'cpc664': ('664.h', 0x9AB5A036),
       'cpc6128': ('6128.h', 0x9E827FE1), 'cpc_amsdos': ('amsdos.h', 0x1FE22ECD)}


def array(path):
    text = re.sub(r'/\*.*?\*/|//[^\n]*', '', open(path, encoding='latin-1').read(), flags=re.S)
    return bytes(int(x, 0) & 255 for x in re.findall(r'0x[0-9a-fA-F]+|\b\d+\b', text[text.index('{'):]))


def put(name, data, crc):
    got = zlib.crc32(data)
    if got != crc:
        sys.exit('%s: %08x, not %08x' % (name, got, crc))
    with open(os.path.join(out, name), 'wb') as f:
        f.write(data)


os.makedirs(out, exist_ok=True)
for name, crc in SPECTRUM.items():
    put(name + '.rom', open(os.path.join(fuse, 'fuse/roms', name + '.rom'), 'rb').read(), crc)
for name, (source, crc) in CPC.items():
    put(name + '.rom', array(os.path.join(cap32, 'cap32/rom', source)), crc)
