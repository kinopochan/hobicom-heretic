/* heretic.ld -- ほびこん (DDR3) で動く Heretic 用のリンカスクリプト
 *
 * doom-hobicom の hobicom/doom.ld.S から写した (.fasttext はまだ無い)。元は SDK の ddr3.ld。違うところ:
 *   - newlib を使うので .init / .fini / .ctors / .dtors / .init_array などを持つ
 *   - スタックを 256KB に (SDK は 32KB)。main は共有メモリのスタックに切り替える (hobicom_main.c)
 *   - スタックの後ろに _end。newlib の malloc は _sbrk (syscalls.c) で _end から
 *     hw_mem_user_end() (実容量の末尾 1MB は起動 ROM の RAM) まで伸ばす
 *
 * ローダ (sdboot) が HOBICOM.SYS を 0x2000_0000 へ読んで jmp する。先頭は crt0 (.text.start)。
 * C のプリプロセッサを通す (Makefile が build/heretic.ld を作る)。
 *
 * 描画の複製 (render_K.o、hobicom/smp.c) の .bss は、大きい表 (RENDER_BIG_BSS) を除いて CPU K の専用メモリへ
 * (.iramK)。描画の途中の変数 (dc_* / floorclip など) は毎列書くので、DDR3 に置くとキャッシュが
 * ライトスルーのため書くたびに全 CPU で 1 本の DDR3 への道に並ぶ。CPU 専用メモリは 0x01xx_xxxx の窓で
 * 64KB ごとに折り返すので、複製 K の番地を 0x0100_0000 + K * 64KB + IRAM_DATA_OFF にすると、どの CPU も
 * 自分の専用メモリの同じ所 (smp.c の WORKER_DATA) を使う。中身は CPU K が自分で 0 にしてから初期化する
 * (ほかの CPU からは見えない)。複製 0 は CPU0 が複数 CPU で描くときに使う (1 CPU のときは同じ所を
 * HB_VBUF3D (3D の画面全体) が使うので、複製 0 は初期化もしない)
 */
#define IRAM_DATA_OFF 0xA200      /* smp.c の WORKER_DATA / WORKER_DATA_END と合わせる */
#define IRAM_DATA_END 0xF000
#define RENDER_BIG_BSS .bss.visplanes .bss.openings .bss.hb_secvalid .bss.viewangletox .bss.drawsegs \
                       .bss.zlight .bss.vissprites .bss.columnofs .bss.scalelight
/* ld は節の番地の式のかっこと (NOLOAD) を取り違えるので、番地 a = 0x0100_0000 + k * 64KB + IRAM_DATA_OFF は数で書く */
#define IRAM_COPY(k, a) \
    .iram##k a (NOLOAD) : { */render_##k.o(.bss .bss.*) }
/* SECTIONS の中に置くと ld が文法エラーにするので、SECTIONS の後ろで確かめる */
#define IRAM_CHECK(k) ASSERT(SIZEOF(.iram##k) <= IRAM_DATA_END - IRAM_DATA_OFF, "render copy bss does not fit in CPU RAM")

ENTRY(_pstart)                    /* --gc-sections の起点 (SDK の crt0_ddr3.S) */
MEMORY {
    DDR3  (rwx) : ORIGIN = 0x20000000, LENGTH = 512M
}
SECTIONS {
    .text : {
        KEEP(*(.text.start))
        *(.text*)
        KEEP(*(.init))
        KEEP(*(.fini))
        *(.rodata*)
        . = ALIGN(4);
    } > DDR3
    .data : {
        . = ALIGN(4);
        __init_array_start = .;
        KEEP(*(SORT(.init_array.*)))
        KEEP(*(.init_array))
        __init_array_end = .;
        __fini_array_start = .;
        KEEP(*(SORT(.fini_array.*)))
        KEEP(*(.fini_array))
        __fini_array_end = .;
        KEEP(*(.ctors)) KEEP(*(.dtors))
        *(.data*)
        . = ALIGN(4);
    } > DDR3
    .bss (NOLOAD) : {
        . = ALIGN(4);
        _bss_start = .;
        */render_[0-9]*.o(RENDER_BIG_BSS)
        EXCLUDE_FILE(*/render_[0-9]*.o) *(.bss*) *(COMMON)
        . = ALIGN(4);
        _bss_end = .;
    } > DDR3
    .stack (NOLOAD) : {
        . = ALIGN(16);
        _stack_bottom = .;
        . += 0x40000;             /* 256KB。溢れると .bss を踏む */
        . = ALIGN(16);
        _stack_top = .;
    } > DDR3
    /* ここからヒープ (syscalls.c の _sbrk)。SH の ELF は C の名前の頭に '_' が付くので、C の _end は __end */
    __end = .;
    _end = .;
    IRAM_COPY(0, 0x0100A200)
    IRAM_COPY(1, 0x0101A200)
    IRAM_COPY(2, 0x0102A200)
    IRAM_COPY(3, 0x0103A200)
    IRAM_COPY(4, 0x0104A200)
    IRAM_COPY(5, 0x0105A200)
    IRAM_COPY(6, 0x0106A200)
    IRAM_COPY(7, 0x0107A200)
    IRAM_COPY(8, 0x0108A200)
    IRAM_COPY(9, 0x0109A200)
    IRAM_COPY(10, 0x010AA200)
    IRAM_COPY(11, 0x010BA200)
    IRAM_COPY(12, 0x010CA200)
    IRAM_COPY(13, 0x010DA200)
    IRAM_COPY(14, 0x010EA200)
    IRAM_COPY(15, 0x010FA200)
    /DISCARD/ : { *(.comment) *(.debug*) *(.eh_frame*) }
}
IRAM_CHECK(0)
IRAM_CHECK(1)
IRAM_CHECK(2)
IRAM_CHECK(3)
IRAM_CHECK(4)
IRAM_CHECK(5)
IRAM_CHECK(6)
IRAM_CHECK(7)
IRAM_CHECK(8)
IRAM_CHECK(9)
IRAM_CHECK(10)
IRAM_CHECK(11)
IRAM_CHECK(12)
IRAM_CHECK(13)
IRAM_CHECK(14)
IRAM_CHECK(15)
