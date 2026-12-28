# make ROMZIP=/path/tgm2p.zip                               rebuild the arcade program, check it, and build the moved versions
# make disc ROMZIP=... SATURN_DISC=/path/any-saturn-game.bin  build/tgm2.cue
# make page ROMZIP=... SATURN_DISC=...                        index.html, the disc creator
ROMZIP ?= tgm2p.zip
SATURN_DISC ?= saturn.bin
CROSS  ?= /opt/sh/bin/sh-elf-
B      := build
ASFLAGS = --isa=sh2 --big -I$(B) -Isrc
LDFLAGS = -L$(B) -Lld

.DELETE_ON_ERROR:
all: $(B)/arcade.ok $(B)/moved.rom $(B)/saturn.elf $(B)/probe.elf $(B)/sh2run
disc: $(B)/tgm2.cue
page: index.html

$(B)/files.mk: tools/*.py symbols.txt
	@mkdir -p $(B)
	python3 tools/extract.py $(ROMZIP) $(B)/prog.bin
	python3 tools/gen.py $(B)/prog.bin symbols.txt $(B)
-include $(B)/files.mk
OBJS = $(CODE_OBJS) $(B)/data_init.o $(B)/data_const.o $(B)/data_pack.o $(B)/vars.o $(B)/boot.o

SAT_OBJS = $(patsubst $(B)/%.o,$(B)/saturn/%.o,$(filter-out $(B)/boot.o,$(OBJS))) $(B)/saturn/start.o $(B)/saturn/fixes.o $(C_OBJS)
C_OBJS = $(patsubst %,$(B)/c/%.o,game sprites background text cd pads save sound)
CFLAGS = -m2 -mb -O2 -std=gnu11 -ffreestanding -fno-common -fno-tree-loop-distribute-patterns -Wall -Wextra -Isrc

$(B)/%.o: $(B)/files.mk src/macros.inc
	@$(CROSS)as $(ASFLAGS) $(B)/$*.s -o $@
# the Saturn build leaves out the arcade start-up code
$(B)/probe.elf: ld/probe.ld ld/game.ld $(OBJS) $(B)/saturn/fixes.o
	@$(CROSS)ld $(LDFLAGS) -T $< $(filter-out $(B)/boot.o,$(OBJS)) $(B)/saturn/fixes.o -o $@ -Map $(B)/probe.map
$(B)/saturn.elf: ld/saturn.ld ld/game.ld $(SAT_OBJS)
	@$(CROSS)ld $(LDFLAGS) -T $< $(SAT_OBJS) $(shell $(CROSS)gcc -m2 -mb -print-libgcc-file-name) -o $@ -Map $(B)/saturn.map
$(B)/saturn/%.o: src/%.s $(B)/files.mk
	@mkdir -p $(@D)
	@$(CROSS)as $(ASFLAGS) --defsym SATURN=1 $< -o $@
$(B)/saturn/%.o: $(B)/files.mk src/macros.inc
	@mkdir -p $(@D)
	@$(CROSS)as $(ASFLAGS) --defsym SATURN=1 $(B)/$*.s -o $@
$(B)/c/%.o: src/%.c src/hw.h
	@mkdir -p $(@D)
	$(CROSS)gcc $(CFLAGS) $(EXTRA) -c $< -o $@
# these run rarely or do little, so small counts more than fast
$(B)/c/text.o $(B)/c/save.o $(B)/c/game.o $(B)/c/cd.o $(B)/c/pads.o: override EXTRA += -Os
# the program for the disc, and the kit: how to make it out of the arcade one
$(B)/MAIN.BIN: $(B)/saturn.elf
	$(CROSS)objcopy -O binary -j .saturn_entry -j .game_code -j .linktab -j .saturn_text -j .game_data $< $@
$(B)/GAME.BIN: $(B)/saturn.elf
	$(CROSS)objcopy -O binary -j .game_const -j .game_pack $< $@
$(B)/kit.json: $(B)/MAIN.BIN $(B)/GAME.BIN tools/makekit.py
	CROSS=$(CROSS) python3 tools/makekit.py $(B)/prog.bin $(B)/saturn.elf $(B)/MAIN.BIN $(B)/GAME.BIN $@
$(B)/tgm2.cue: $(B)/kit.json creator/*.js
	node creator/make.js cue $@ $< $(ROMZIP) $(SATURN_DISC)
index.html: $(B)/kit.json creator/*.js creator/page.html
	node creator/make.js page $< $(ROMZIP) $(SATURN_DISC)
$(B)/%.elf: ld/%.ld ld/game.ld $(OBJS)
	@$(CROSS)ld $(LDFLAGS) -T $< $(OBJS) -o $@ -Map $(B)/$*.map
$(B)/%.bin: $(B)/%.elf
	$(CROSS)objcopy -O binary $< $@
$(B)/arcade.rom: $(B)/arcade.bin tools/mkrom.py
	python3 tools/mkrom.py $< $@
$(B)/arcade.ok: $(B)/arcade.rom
	@cmp $< $(B)/prog.bin && echo "identical to the original program" | tee $@
$(B)/sh2run: test/sh2run.c
	gcc -O2 -o $@ $<
$(B)/moved.rom: $(B)/moved.bin tools/mkrom.py
	python3 tools/mkrom.py $< $@ --poison $(B)/moved.elf
# test disc that shows captured screens: make viewer SCENES=file (see test/saturn/scenes.py)
viewer: disc
	@mkdir -p $(B)/viewer
	for f in game sprites background text cd pads save sound; do $(CROSS)gcc $(CFLAGS) -Os -DVIEWER -c src/$$f.c -o $(B)/viewer/$$f.o || exit 1; done
	$(CROSS)gcc $(CFLAGS) -Os -c test/saturn/viewer.c -o $(B)/viewer/viewer.o
	mkdir -p $(B)/viewer/c && mv $(B)/viewer/*.o $(B)/viewer/c/
	$(CROSS)ld $(LDFLAGS) -T ld/saturn.ld $(filter-out $(C_OBJS),$(SAT_OBJS)) $(B)/viewer/c/*.o $(shell $(CROSS)gcc -m2 -mb -print-libgcc-file-name) -o $(B)/viewer/v.elf
	$(CROSS)objcopy -O binary -j .saturn_entry -j .game_code -j .linktab -j .saturn_text -j .game_data $(B)/viewer/v.elf $(B)/viewer/MAIN.BIN
	$(CROSS)objcopy -O binary -j .game_const -j .game_pack $(B)/viewer/v.elf $(B)/viewer/GAME.BIN
	cp $(SCENES) $(B)/viewer/SCENES.BIN
	CROSS=$(CROSS) python3 tools/makekit.py $(B)/prog.bin $(B)/viewer/v.elf $(B)/viewer/MAIN.BIN $(B)/viewer/GAME.BIN $(B)/viewer/kit.json
	node creator/make.js cue $(B)/viewer/viewer.cue $(B)/viewer/kit.json $(ROMZIP) $(SATURN_DISC) $(B)/viewer/SCENES.BIN
clean:
	rm -rf $(B)
.SECONDARY:
.PHONY: all disc page viewer clean
