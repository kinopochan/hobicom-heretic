# hobicom-heretic -- Chocolate Doom の Heretic を ほびこん (SH-2、DDR3 で動く .SYS) 向けに組む
#
#   make             → build/HERETIC.SYS  (画面とキー入力あり)
#   make headless    → build/HTICHL.SYS   (表示なし、-timedemo のフレーム数とハッシュを UART に出す)
#   make sd          → build/heretic.img  (HERETIC.SYS を HOBICOM.SYS に、$(WAD) を HERETIC1.WAD に)
#   make sd-headless → build/htichl.img
#   make sd-timedemo → build/htictd.img   (heretic.img + HERETIC.ARG = -timedemo demo1。実機の速さを測る)
#
# 共通部分 (src/*.c) はほびこん版 DOOM (hobicom-doom) の doomgeneric (Chocolate Doom 2.1.0 相当 + ほびこん向けの変更) から写した物、
# Heretic (src/heretic/) は Chocolate Doom 2.1.0 の src/heretic。
# SDK はほびこんの SDK (公開版 https://github.com/kinopochan/hobicom-sdk、SDK= で場所を変えられる)。
# C ライブラリは sh-elf-gcc に付いている newlib (m2)。OS に頼る部分は hobicom/syscalls.c。

# 場所を変えるときは make SDK=... MKSD=... か、local.mk (git に入れない) に SDK := ... / MKSD := ...
-include local.mk
SDK      ?= ../hobicom-sdk
MKSD     ?= ../hobicom-qemu/tools/mksd.sh
WAD      ?= wad/HERETIC1.WAD

CC       = sh-elf-gcc
OBJCOPY  = sh-elf-objcopy
OBJDUMP  = sh-elf-objdump

ARCH     = -m2 -mb
OPT     ?= -O2
DEFS     = -DCMAP256 -DDOOMGENERIC_RESX=320 -DDOOMGENERIC_RESY=200 -D_DEFAULT_SOURCE -DHOBICOM -DFEATURE_SOUND
CFLAGS   = $(ARCH) $(OPT) $(DEFS) -ffunction-sections -fdata-sections -I $(SDK)
# 上流のコードは警告をそのまま (-w)。ほびこん側は -Wall
CMN_CFLAGS = $(CFLAGS) -w -I src
# Heretic は .h で宣言だけの変数の重なり (gametic など) を共通のブロックにまとめる前提 (昔の gcc の既定) なので -fcommon
HTC_CFLAGS = $(CFLAGS) -w -fcommon -I src/heretic -I src -I hobicom/compat
HB_CFLAGS  = $(CFLAGS) -Wall -Wextra -Wno-unused-parameter -I src
# ほびこん側で Heretic のヘッダを使う物 (layers.c / smp.c / r_hbsmp.c / render_copies.c)
HBH_CFLAGS = $(HB_CFLAGS) -I src/heretic -I hobicom
# 描画のファイルは -fno-common: 変数を .bss.名前 の節に置く (複製の .bss を CPU 専用メモリへ振り分ける、
# 複製で元の物を見る変数の定義を弱くする。どちらも「共通」の形ではできない)
RENDER_FILES = r_bsp r_segs r_plane r_things r_draw r_main

B        ?= build

# 3D と 2D をレイヤに分ける (hobicom/layers.c)、複数 CPU で描く (hobicom/smp.c) ために包む関数
LAYER_WRAP = R_InitBuffer R_RenderPlayerView R_DrawViewBorder R_DrawTopBorder R_ExecuteSetViewSize \
             W_CacheLumpNum W_CacheLumpName W_ReleaseLumpNum W_ReleaseLumpName
LDFLAGS  = $(ARCH) -nostartfiles -T $(B)/heretic.ld -Wl,--gc-sections -Wl,--no-warn-rwx-segments \
           $(foreach f,$(LAYER_WRAP),-Wl,--wrap=$(f))
# fpu_hw.S / div_hw.S は libgcc の浮動小数 / 32bit 割り算を横取りするので -lgcc より前
LIBS     = -lc -lm -lgcc

# 共通部分 (doomgeneric から。DOOM だけの物は入れない)
CMN_SRC = dummy d_event d_iwad d_loop d_mode i_cdmus i_endoom i_joystick i_scale i_sound i_system i_timer \
          memio m_argv m_bbox m_cheat m_config m_controls m_fixed m_misc sha1 tables v_video \
          w_checksum w_file w_file_stdc w_main w_wad z_zone i_input i_video doomgeneric
# Heretic (deh_* は FEATURE_DEHACKED を切っているので入れない)
HTC_SRC = $(filter-out deh_% heretic_icon,$(basename $(notdir $(wildcard src/heretic/*.c))))

CMN_OBJ  = $(addprefix $(B)/cmn/, $(addsuffix .o, $(CMN_SRC)))
HTC_OBJ  = $(addprefix $(B)/htc/, $(addsuffix .o, $(HTC_SRC)))
SYS_OBJ  = $(B)/crt0_ddr3.o $(B)/fpu_hw.o $(B)/div_hw.o $(B)/syscalls.o $(B)/compat.o $(B)/layers.o $(B)/fastmem.o \
           $(B)/r_strip.o $(B)/r_hbsmp.o $(B)/smp.o $(B)/render_copies.o $(COPY_OBJ) $(B)/sound.o $(B)/music.o

# ---- 描画の複製 (複数 CPU で 3D の帯を描く、hobicom/smp.c) ----
# 描画のファイルを ld -r で 1 つにまとめ、中で定義している名前に hbK_ を付けた複製を K = 0..NCOPIES-1 作る
# (CPU K が使う。描画の途中の状態 = グローバル変数が CPU ごとになる。C は書き換えない)
NCOPIES  = 16
RENDER_SET = $(addprefix $(B)/htc/, $(addsuffix .o, $(RENDER_FILES))) $(B)/cmn/m_fixed.o $(B)/r_strip.o $(B)/r_hbsmp.o
COPY_OBJ = $(foreach k,$(shell seq 0 $$(($(NCOPIES) - 1))),$(B)/render_$(k).o)

all: $(B)/HERETIC.SYS
headless: $(B)/HTICHL.SYS

$(B)/cmn/%.o: src/%.c
	@mkdir -p $(dir $@)
	$(CC) $(CMN_CFLAGS) -c $< -o $@

$(B)/htc/%.o: src/heretic/%.c
	@mkdir -p $(dir $@)
	$(CC) $(HTC_CFLAGS) $(if $(filter $*,$(RENDER_FILES)),-fno-common) -c $< -o $@

$(B)/r_strip.o: hobicom/r_strip.c
	@mkdir -p $(B)
	$(CC) $(HB_CFLAGS) -c $< -o $@

$(B)/r_hbsmp.o: hobicom/r_hbsmp.c
	@mkdir -p $(B)
	$(CC) $(HBH_CFLAGS) -c $< -o $@

$(B)/smp.o: hobicom/smp.c hobicom/hb.h hobicom/render_copies.h
	@mkdir -p $(B)
	$(CC) $(HBH_CFLAGS) -c $< -o $@

$(B)/render_all.o: $(RENDER_SET)
	sh-elf-ld -r -o $@ $(RENDER_SET)

$(B)/render_%.o: $(B)/render_all.o hobicom/mkcopies.sh
	sh hobicom/mkcopies.sh copy $< $* $@

$(B)/render_copies.c: hobicom/mkcopies.sh Makefile
	@mkdir -p $(B)
	sh hobicom/mkcopies.sh table $(NCOPIES) > $@

$(B)/render_copies.o: $(B)/render_copies.c hobicom/render_copies.h
	$(CC) $(HBH_CFLAGS) -c $< -o $@

$(B)/syscalls.o: hobicom/syscalls.c
	@mkdir -p $(B)
	$(CC) $(HB_CFLAGS) -c $< -o $@

$(B)/layers.o: hobicom/layers.c hobicom/hb.h
	@mkdir -p $(B)
	$(CC) $(HBH_CFLAGS) -c $< -o $@

$(B)/fastmem.o: hobicom/fastmem.c
	@mkdir -p $(B)
	$(CC) $(HB_CFLAGS) -c $< -o $@

$(B)/sound.o: hobicom/sound.c
	@mkdir -p $(B)
	$(CC) $(HB_CFLAGS) -c $< -o $@

$(B)/music.o: hobicom/music.c
	@mkdir -p $(B)
	$(CC) $(HB_CFLAGS) -c $< -o $@

$(B)/compat.o: hobicom/compat.c
	@mkdir -p $(B)
	$(CC) $(HB_CFLAGS) -c $< -o $@

$(B)/backend.o: hobicom/hobicom_main.c hobicom/hb.h
	@mkdir -p $(B)
	$(CC) $(HB_CFLAGS) -c $< -o $@

$(B)/backend_hl.o: hobicom/hobicom_main.c hobicom/hb.h
	@mkdir -p $(B)
	$(CC) $(HB_CFLAGS) -DHEADLESS -c $< -o $@

$(B)/crt0_ddr3.o: $(SDK)/crt0_ddr3.S
	@mkdir -p $(B)
	$(CC) $(ARCH) -c $< -o $@

$(B)/fpu_hw.o: $(SDK)/fpu_hw.S
	@mkdir -p $(B)
	$(CC) $(ARCH) -DFPU_NOLOCK -c $< -o $@

$(B)/div_hw.o: $(SDK)/div_hw.S
	@mkdir -p $(B)
	$(CC) $(ARCH) -c $< -o $@

# リンカスクリプトは C のプリプロセッサを通す
$(B)/heretic.ld: hobicom/heretic.ld.S
	@mkdir -p $(B)
	$(CC) -E -P -x c $< -o $@

$(B)/heretic.elf: $(SYS_OBJ) $(B)/backend.o $(CMN_OBJ) $(HTC_OBJ) $(B)/heretic.ld
	$(CC) $(LDFLAGS) -o $@ $(SYS_OBJ) $(B)/backend.o $(CMN_OBJ) $(HTC_OBJ) $(LIBS)

$(B)/htichl.elf: $(SYS_OBJ) $(B)/backend_hl.o $(CMN_OBJ) $(HTC_OBJ) $(B)/heretic.ld
	$(CC) $(LDFLAGS) -o $@ $(SYS_OBJ) $(B)/backend_hl.o $(CMN_OBJ) $(HTC_OBJ) $(LIBS)

$(B)/HERETIC.SYS: $(B)/heretic.elf
	$(OBJCOPY) -O binary -j .text -j .data -j .fast $< $@
	@ls -l $@

$(B)/HTICHL.SYS: $(B)/htichl.elf
	$(OBJCOPY) -O binary -j .text -j .data -j .fast $< $@
	@ls -l $@

# SD イメージ (FAT、mksd.sh は名前を 8.3 の大文字にする)
$(B)/HERETIC1.WAD: $(WAD)
	cp $< $@

sd: $(B)/HERETIC.SYS $(B)/HERETIC1.WAD
	MKSD_SIZE_MB=64 $(MKSD) $(B)/heretic.img $(B)/HERETIC.SYS $(B)/HERETIC1.WAD

sd-headless: $(B)/HTICHL.SYS $(B)/HERETIC1.WAD
	MKSD_SIZE_MB=64 $(MKSD) $(B)/htichl.img $(B)/HTICHL.SYS $(B)/HERETIC1.WAD

# timedemo: 終わると黒地のテキスト面に "timed N gametics in M realtics" (Heretic の G_CheckDemoStatus)
$(B)/td/HERETIC.ARG: hobicom/HERETIC.ARG.timedemo
	@mkdir -p $(dir $@)
	cp $< $@

sd-timedemo: $(B)/HERETIC.SYS $(B)/HERETIC1.WAD $(B)/td/HERETIC.ARG
	MKSD_SIZE_MB=64 $(MKSD) $(B)/htictd.img $(B)/HERETIC.SYS $(B)/HERETIC1.WAD $(B)/td/HERETIC.ARG

dis: $(B)/heretic.elf
	$(OBJDUMP) -d $< > $(B)/heretic.dis

clean:
	rm -rf $(B)

.PHONY: all headless sd sd-headless sd-timedemo dis clean
