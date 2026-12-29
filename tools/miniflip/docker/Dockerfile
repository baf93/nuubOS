FROM ubuntu:24.04
RUN apt-get update && DEBIAN_FRONTEND=noninteractive apt-get install -y --no-install-recommends \
 build-essential gcc-arm-linux-gnueabihf gcc-9-arm-linux-gnueabihf libc6-dev-armhf-cross gdb-multiarch \
 ninja-build pkg-config python3 python3-venv python3-pip python3-tomli libglib2.0-dev libpixman-1-dev libfdt-dev zlib1g-dev \
 git ca-certificates bc flex bison libssl-dev libelf-dev cpio kmod xz-utils lzop lz4 device-tree-compiler busybox-static socat u-boot-tools squashfs-tools perl rsync file \
 && rm -rf /var/lib/apt/lists/*
