# title: 32-bit programs may use the old barrier instructions (Unity games ended with SIGILL)
# level: nightly
# layer: D
# timeout: 20
# Discord 2026-12-27 (a 32-bit Unity port): CP15 DMB, DSB and ISB. The program
# is made here: three barriers, then exit(7).
qa_restore 'rm -f /tmp/qa-cp15'
check "the processor runs them itself, no trap" test "$(remote 'cat /proc/sys/abi/cp15_barrier')" = 2
python3 - <<'P' | remote 'cat > /tmp/qa-cp15; chmod +x /tmp/qa-cp15'
import struct, sys
code = struct.pack('<7I', 0xe3a00000, 0xee070fba, 0xee070f9a, 0xee070f95, 0xe3a00007, 0xe3a07001, 0xef000000)
n = 52 + 32 + len(code)
sys.stdout.buffer.write(b'\x7fELF\x01\x01\x01' + bytes(9) + struct.pack('<HHIIIIIHHHHHH', 2, 40, 1, 0x10054, 52, 0, 0x5000400, 52, 32, 1, 0, 0, 0)
                        + struct.pack('<8I', 1, 0, 0x10000, 0x10000, n, n, 5, 0x1000) + code)
P
check "a 32-bit program with them ends well" test "$(remote '/tmp/qa-cp15; echo $?')" = 7
qa_done
