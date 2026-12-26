TARGET = beatprobe
OBJS = main.o
CFLAGS = -O2 -Wall
EXTRA_TARGETS = EBOOT.PBP
PSP_EBOOT_TITLE = Beat Probe
LIBS = -lpspaudio -lpspgu
PSPSDK = $(shell psp-config --pspsdk-path)
include $(PSPSDK)/lib/build.mak
