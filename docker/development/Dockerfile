# nuubOS development container (docs/technical/building.md).
# Multi-architecture: linux/amd64 (Linux PCs) and linux/arm64 (Apple Silicon
# Macs, native, no emulation). Buildroot builds its own cross toolchain, so
# the host architecture does not change the image that comes out.
FROM ubuntu:24.04

ARG DEBIAN_FRONTEND=noninteractive

RUN apt-get update && apt-get install -y     bash     bc     bison     build-essential     ca-certificates     cpio     file     flex     git     libelf-dev     libncurses-dev     libssl-dev     locales     make     patch     perl     python3     python3-dev     python3-setuptools     rsync     sed     unzip     wget     xz-utils     && rm -rf /var/lib/apt/lists/*

RUN locale-gen en_US.UTF-8

ENV LANG=en_US.UTF-8
ENV LC_ALL=en_US.UTF-8

# A regular user for macOS (scripts/dev-mac.sh): Docker volumes there are not
# owned by the Mac user, so the build runs as "builder" (uid 1000). On Linux
# scripts/dev.sh keeps passing --user "$(id -u):$(id -g)" as before.
RUN (id -u ubuntu >/dev/null 2>&1 && userdel -r ubuntu || true) \
    && useradd -m -u 1000 -s /bin/bash builder

WORKDIR /workspace
