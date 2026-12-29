#!/bin/bash
cd /w/build; cp nor-boot.bin nor-run.bin
timeout 25 qemu/qemu-system-arm -M miyoomini-plus -drive if=mtd,format=raw,file=nor-run.bin -display none -audio none -serial file:uboot-serial.log -monitor none -d unimp,guest_errors -D uboot-qemu.log
