#!/usr/bin/env python3
"""Image formats of the self-built QA test ROMs (our own code):
  mkrom.py a78  CODE.bin OUT   Atari 7800 .a78 header around a 32 KB ROM
  mkrom.py ws   CODE.bin OUT   WonderSwan 128 KB ROM: code at F000:0000, reset jump + header
  mkrom.py sna  CODE.bin OUT   Amstrad CPC 6128 snapshot (v1), code at 0x4000
  mkrom.py adf  -        OUT   Amiga floppy with a boot block (68000 code below)
  mkrom.py pad  CODE.bin OUT   pad to a power of two (min 8 KB) with 0xFF
  mkrom.py mgt  SECTOR.bin OUT SAM Coupé 800 KB MGT disk, SECTOR (512 bytes) at track 4 sector 1
  mkrom.py pcecd CODE.bin OUT  PC Engine CD data track OUT.iso (+ OUT.cue): IPL block, CODE at $3090
"""
import struct, sys


def a78(code):
    h = bytearray(128)
    h[0] = 1
    h[1:17] = b'ATARI7800'.ljust(16, b'\0')
    h[17:49] = b'nuubOS QA'.ljust(32, b'\0')
    h[49:53] = struct.pack('>I', len(code))
    h[55], h[56] = 1, 1            # joysticks
    h[100:128] = b'ACTUAL CART DATA STARTS HERE'
    return bytes(h) + code


def ws(code):
    rom = bytearray(b'\xff' * 0x20000)
    rom[0x10000:0x10000 + len(code)] = code
    hdr = bytes([0xEA]) + struct.pack('<HH', 0x0000, 0xF000) + bytes([0, 0, 0, 1, 0, 0, 0, 0x04, 0])
    rom[-16:-2] = hdr
    rom[-2:] = struct.pack('<H', sum(rom[:-2]) & 0xFFFF)
    return bytes(rom)


def sna(code):
    h = bytearray(256)
    h[0:8] = b'MV - SNA'
    h[0x10] = 1
    h[0x21:0x23] = struct.pack('<H', 0xBFF0)     # SP
    h[0x23:0x25] = struct.pack('<H', 0x4000)     # PC
    h[0x25] = 1                                  # IM 1, interrupts off (IFF = 0)
    h[0x2F:0x40] = bytes([0x54, 0x4E, 0x5C, 0x4C] + [0x54] * 12 + [0x54])  # palette, border
    h[0x40] = 0x8D                               # mode 1, both ROMs off
    crtc = [63, 40, 46, 0x8E, 38, 0, 25, 30, 0, 7, 0, 0, 0x30, 0, 0, 0, 0, 0]
    h[0x43:0x55] = bytes(crtc)
    h[0x59] = 0x82                               # PPI control
    h[0x6B:0x6D] = struct.pack('<H', 64)         # 64 KB dump
    ram = bytearray(65536)
    ram[0x4000:0x4000 + len(code)] = code
    return bytes(h) + bytes(ram)


# 68000 boot block code: interrupts and DMA off, COLOR00 steps once per frame
# (waits for the beam on line 0x2C).
AMIGA = bytes.fromhex(
    '41F900DFF000'      # lea $dff000,a0
    '317C7FFF009A'      # move.w #$7fff,$9a(a0)   INTENA off
    '317C7FFF0096'      # move.w #$7fff,$96(a0)   DMACON off
    '7000'              # moveq #0,d0
    '12280006'          # w1: move.b 6(a0),d1     VHPOSR high byte = line
    '0C01002C'          # cmp.b #$2c,d1
    '66F6'              # bne.s w1
    '31400180'          # move.w d0,$180(a0)      COLOR00
    '5240'              # addq.w #1,d0
    '12280006'          # w2: move.b 6(a0),d1
    '0C01002C'          # cmp.b #$2c,d1
    '67F6'              # beq.s w2
    '60E4'              # bra.s w1
)


def adf(_):
    bb = bytearray(1024)
    bb[0:4] = b'DOS\0'
    bb[8:12] = struct.pack('>I', 880)
    bb[12:12 + len(AMIGA)] = AMIGA
    s = 0
    for i in range(0, 1024, 4):
        s += struct.unpack('>I', bb[i:i + 4])[0]
        if s > 0xFFFFFFFF:
            s = (s & 0xFFFFFFFF) + 1
    bb[4:8] = struct.pack('>I', ~s & 0xFFFFFFFF)
    disk = bytearray(901120)
    disk[0:1024] = bb
    # An empty, valid OFS volume "QA": root block 880, bitmap block 881.
    def put(block, longs):
        data = bytearray(512)
        for i, v in longs.items():
            data[i * 4:i * 4 + 4] = struct.pack('>I', v & 0xFFFFFFFF)
        return data
    root = put(880, {0: 2, 3: 72, 78: 0xFFFFFFFF, 79: 881, 127: 1})
    root[0x1B0] = 2
    root[0x1B1:0x1B3] = b'QA'
    root[0x14:0x18] = struct.pack('>I', -sum(struct.unpack('>128I', root)) & 0xFFFFFFFF)
    bits = bytearray(b'\xff' * 220)             # 1758 blocks (2..1759), 1 = free
    for blk in (880, 881):
        i = blk - 2
        bits[i // 32 * 4 + 3 - (i % 32) // 8] &= ~(1 << (i % 8)) & 0xFF
    bm = bytearray(512)
    bm[4:4 + 220] = bits
    bm[0:4] = struct.pack('>I', -sum(struct.unpack('>128I', bm)) & 0xFFFFFFFF)
    disk[880 * 512:881 * 512] = root
    disk[881 * 512:882 * 512] = bm
    return bytes(disk)


def mgt(sector):
    disk = bytearray(819200)       # 80 tracks x 2 sides x 10 sectors x 512, sides interleaved
    off = (4 * 2 + 0) * 10 * 512   # track 4, side 0, sector 1
    disk[off:off + 512] = sector[:512].ljust(512, b'\0')
    return bytes(disk)


def pcecd(code, out):
    iso = bytearray(2048 * 300)                 # 300 sectors (600 KB)
    # Sectors 0-1: the IPL header of HuC's ipl-scd.dat (build.sh fetches it):
    # its information block already says IPLBLN 0, IPLJMP $0090 (code at
    # $3090 of the 2nd sector, loaded at $3000); ours replaces its loader.
    iso[0:4096] = open('/out/.dl/ipl-scd.dat', 'rb').read()[:4096]
    s1 = 2048
    assert iso[s1 + 3] == 0 and iso[s1 + 6:s1 + 8] == b'\x90\x00', 'unexpected IPL block'
    iso[s1 + 0x90:s1 + 0x90 + len(code)] = code
    name = out.rsplit('/', 1)[-1]
    open(out + '.iso', 'wb').write(iso)
    return ('FILE "%s.iso" BINARY\n  TRACK 01 MODE1/2048\n    INDEX 01 00:00:00\n' % name).encode()


def pad(code):
    n = 8192
    while n < len(code):
        n *= 2
    return code + b'\xff' * (n - len(code))


kind, src, out = sys.argv[1:4]
code = open(src, 'rb').read() if src != '-' else b''
if kind == 'pcecd':
    open(out + '.cue', 'wb').write(pcecd(code, out))
    sys.exit(0)
open(out, 'wb').write({'a78': a78, 'ws': ws, 'sna': sna, 'adf': adf, 'pad': pad, 'mgt': mgt}[kind](code))
