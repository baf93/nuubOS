#!/bin/bash
# vk.sh TARGETS : the 4.9.84 tree prepared for modules (in the container)
export PATH=/w/trial/bin:$PATH; F=/w/src/linux-vendor; exec make -f Makefile -C $F ARCH=arm CROSS_COMPILE=arm-linux-gnueabihf- CC=arm-linux-gnueabihf-gcc-9 HOSTCFLAGS=-fcommon SSTAR_CHIP_NAME=infinity2m O=/w/build/vendor49 "$@"
