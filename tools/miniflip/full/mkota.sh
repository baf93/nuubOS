#!/bin/bash
# mkota.sh NAME VERSION SERIAL [broken] : a signed update for the test card only (test key), from the built image.
# broken = the new system never gets past init.
cd ~/nuubos-diag/miniflip/full/ota || exit 1
R=/home/baf/Projects/nuubOS-miniflip O=$R/output/miniflip N=$1
[ -e key.pem ] || openssl genpkey -algorithm ed25519 -out key.pem
PUB=$(openssl pkey -in key.pem -pubout -outform DER | tail -c 32 | od -An -tx1 | tr -d ' \n')
[ updatectl -nt $R/package/nuubos/nuubos-update/src/updatectl.c ] || $O/host/bin/arm-buildroot-linux-gnueabihf-gcc -O2 -std=c11 -D_GNU_SOURCE \
  -D_FILE_OFFSET_BITS=64 -DUPDATE_PUBKEY_HEX="\"$PUB\"" -DUPDATE_PLATFORM='"ssd202d"' -DUPDATE_DEFAULT_CHANNEL='"nightly"' \
  $R/package/nuubos/nuubos-update/src/updatectl.c -o updatectl -lcurl -lsodium -lz || exit 1
mkdir -p $N; T=$(mktemp -d /dev/shm/ota.XXXX); trap 'rm -rf "${T:?}"' EXIT
# a small system (the emulated card writes 0.5 MB/s): one core, no music, fonts for Asian languages, ScummVM data, Syncthing
cat > $T/mk <<M
cd $T && mkdir r && tar -xf $O/images/rootfs.tar -C r --exclude='*/home-music/*.mp3' --exclude='*/scummvm/extra/*' --exclude='*/NotoSansCJK*' --exclude='*bin/syncthing' && find r/usr/lib/libretro -name '*.so' ! -name 'fceumm*' -delete && \
/sbin/mkfs.ext4 -q -d r -L rootfs $PWD/$N/rootfs 330M
M
rm -f $N/rootfs; $O/host/bin/fakeroot -l $O/host/lib/libfakeroot.so -f $O/host/bin/faked bash $T/mk || exit 1
sed "s/^VERSION_ID=.*/VERSION_ID=$2/" $O/target/etc/os-release > $N/os-release; echo $3 > $N/serial
{ echo "cd /usr/bin"; echo "rm nuubos-updatectl"; echo "write updatectl nuubos-updatectl"; echo "sif nuubos-updatectl mode 0100755"
  echo "cd /etc"; debugfs -R 'stat /etc/os-release' $N/rootfs 2>/dev/null | grep -q 'Type: symlink' && echo "cd /usr/lib"
  echo "rm os-release"; echo "write $N/os-release os-release"
  echo "cd /usr/share/nuubos"; echo "rm build-serial"; echo "write $N/serial build-serial"
  [ "$4" = broken ] && { printf '#!/bin/sh\nexit 1\n' > badinit; echo "cd /sbin"; echo "rm init"; echo "write badinit init"; echo "sif init mode 0100755"; }; } > $N/cmds
/sbin/debugfs -w -f $N/cmds $N/rootfs 2>&1 | grep -iv '^debugfs\|^Allocated' ; /sbin/e2fsck -fp $N/rootfs | tail -1
ISHA=$(sha256sum < $N/rootfs | cut -d' ' -f1); ISIZE=$(stat -c %s $N/rootfs)
pigz -c -6 $N/rootfs > $N/payload 2>/dev/null || gzip -c $N/rootfs > $N/payload; rm $N/rootfs
printf 'format=2\nplatform=ssd202d\nchannel=nightly\nversion=%s\nserial=%s\nbuild=test\npayload=x/nuubos-system-ssd202d-%s.img.gz\nsize=%s\nsha256=%s\nimage_size=%s\nimage_sha256=%s\nnotes=- Test\n' \
  $2 $3 $2 $(stat -c %s $N/payload) $(sha256sum < $N/payload | cut -d' ' -f1) $ISIZE $ISHA > $N/manifest
openssl pkeyutl -sign -inkey key.pem -rawin -in $N/manifest -out $N/manifest.sig; ls -la $N
