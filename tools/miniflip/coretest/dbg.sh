# dbg.sh CORE GAME : where it crashes
cd /w/coretest
timeout 50 /w/build/qemu-user/qemu-arm -g 1234 -L /t ./runcore2 $1 "$2" biosdir save out/x 100 100 > /tmp/o 2>&1 & P=$!
sleep 1
timeout 40 gdb-multiarch -q -batch -iex 'set auto-load safe-path /' -ex 'set sysroot /t' -ex 'file runcore2' -ex 'target remote :1234' -ex 'b dlsym' -ex c -ex 'delete' -ex "python
import subprocess" -ex c -ex 'info sharedlibrary' -ex bt -ex 'x/8i $pc-12' -ex 'info registers r0 r1 r2 r3 r4 r5 r6 r7 r8 r9 r10 r11 r12 sp lr pc cpsr' 2>&1 | grep -v auto-load | tail -${3:-45}; tail -3 /tmp/o; kill $P 2>/dev/null
