# Self-built QA test ROMs (build.sh runs this in the nuubos-qa-fixtures container).
SRC ?= .
OUT ?= out
MK = python3 $(SRC)/mkrom.py
Z80 = sdasz80 -o $@.rel $< && sdldz80 -n -i $@.ihx $@.rel >/dev/null && makebin -s 65536 $@.ihx

all: $(OUT)/lynx/qa-lynx.lnx $(OUT)/supervision/qa-supervision.sv $(OUT)/atari7800/qa-atari7800.a78 \
     $(OUT)/wonderswan/qa-wonderswan.ws $(OUT)/sg1000/qa-sg1000.sg $(OUT)/amstradcpc/qa-amstradcpc.sna \
     $(OUT)/amiga/qa-amiga.adf $(OUT)/samcoupe/qa-samcoupe.mgt \
     $(OUT)/pcecd/qa-pcecd.cue $(OUT)/j2me/qa-j2me.jar

$(OUT)/lynx/qa-lynx.lnx: $(SRC)/lynx/main.c
	mkdir -p $(@D) && cl65 -t lynx -O -o $@ $<
$(OUT)/supervision/qa-supervision.sv: $(SRC)/supervision/main.c
	mkdir -p $(@D) && cl65 -t supervision -O -o $@ $<
$(OUT)/atari7800/qa-atari7800.a78: $(SRC)/atari7800/main.s $(SRC)/atari7800/rom.cfg
	mkdir -p $(@D) && cl65 -t none -C $(SRC)/atari7800/rom.cfg -o /tmp/a7800.bin $< && $(MK) a78 /tmp/a7800.bin $@
$(OUT)/wonderswan/qa-wonderswan.ws: $(SRC)/wonderswan/main.asm
	mkdir -p $(@D) && nasm -f bin -o /tmp/ws.bin $< && $(MK) ws /tmp/ws.bin $@
$(OUT)/sg1000/qa-sg1000.sg: $(SRC)/sg1000/main.s
	mkdir -p $(@D) && cp $< /tmp/sg.s && cd /tmp && sdasz80 -o sg.rel sg.s && sdldz80 -n -i sg.ihx sg.rel && makebin -s 8192 sg.ihx sg.bin && $(MK) pad /tmp/sg.bin $@
$(OUT)/amstradcpc/qa-amstradcpc.sna: $(SRC)/amstradcpc/main.s
	mkdir -p $(@D) && cp $< /tmp/cpc.s && cd /tmp && sdasz80 -o cpc.rel cpc.s && sdldz80 -n -i cpc.ihx cpc.rel && makebin -s 65536 cpc.ihx cpc.full && dd if=cpc.full of=cpc.bin bs=16384 skip=1 count=1 2>/dev/null && $(MK) sna /tmp/cpc.bin $@
$(OUT)/amiga/qa-amiga.adf: $(SRC)/mkrom.py
	mkdir -p $(@D) && $(MK) adf - $@
$(OUT)/samcoupe/qa-samcoupe.mgt: $(SRC)/samcoupe/main.s
	mkdir -p $(@D) && cp $< /tmp/sam.s && cd /tmp && sdasz80 -o sam.rel sam.s && sdldz80 -n -i sam.ihx sam.rel && makebin -s 65536 sam.ihx sam.full && dd if=sam.full of=sam.bin bs=512 skip=64 count=1 2>/dev/null && $(MK) mgt /tmp/sam.bin $@
$(OUT)/pcecd/qa-pcecd.cue: $(SRC)/pcecd/main.s $(SRC)/pcecd/rom.cfg
	mkdir -p $(@D) && cl65 -t none --cpu huc6280 -C $(SRC)/pcecd/rom.cfg -o /tmp/pcecd.bin $< && $(MK) pcecd /tmp/pcecd.bin $(OUT)/pcecd/qa-pcecd

# J2ME MIDlet: a minimal CLDC/MIDP app (stubs for compilation only).
J2ME_STUBS = $(SRC)/j2me/stubs/javax/microedition/midlet/MIDlet.java \
	$(SRC)/j2me/stubs/javax/microedition/lcdui/Displayable.java \
	$(SRC)/j2me/stubs/javax/microedition/lcdui/Display.java \
	$(SRC)/j2me/stubs/javax/microedition/lcdui/Canvas.java \
	$(SRC)/j2me/stubs/javax/microedition/lcdui/Graphics.java
$(OUT)/j2me/qa-j2me.jar: $(SRC)/j2me/QA.java $(SRC)/j2me/QACanvas.java $(SRC)/j2me/MANIFEST.MF $(J2ME_STUBS)
	mkdir -p $(@D)
	rm -rf $@.classes && mkdir -p $@.classes/stubs $@.classes/app
	javac -nowarn -source 8 -target 8 -d $@.classes/stubs $(J2ME_STUBS)
	javac -nowarn -source 8 -target 8 -classpath $@.classes/stubs -d $@.classes/app $(SRC)/j2me/QA.java $(SRC)/j2me/QACanvas.java
	jar cfm $@ $(SRC)/j2me/MANIFEST.MF -C $@.classes/app .
	rm -rf $@.classes
