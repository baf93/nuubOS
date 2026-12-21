# Toolchains for the self-built QA test ROMs (tests/qa/fixtures/src, our own
# code): cc65/ca65 (6502: Lynx, Supervision, Atari 7800), SDCC sdasz80 (Z80:
# SG-1000, Amstrad CPC, SAM Coupé), NASM (V30: WonderSwan), OpenJDK (J2ME
# MIDlet); Amiga and the image headers are written by Python.
FROM ubuntu:24.04
RUN apt-get update && apt-get install -y --no-install-recommends cc65 sdcc nasm python3 make default-jdk-headless && rm -rf /var/lib/apt/lists/*
