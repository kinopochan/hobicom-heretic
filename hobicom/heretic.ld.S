/* heretic.ld -- ほびこん (DDR3) で動く Heretic 用のリンカスクリプト
 *
 * doom-hobicom の hobicom/doom.ld.S から写した (段階 1 の版: .fasttext と描画の複製の .iramK は
 * まだ無い)。元は SDK の ddr3.ld。違うところ:
 *   - newlib を使うので .init / .fini / .ctors / .dtors / .init_array などを持つ
 *   - スタックを 256KB に (SDK は 32KB)。main は共有メモリのスタックに切り替える (hobicom_main.c)
 *   - スタックの後ろに _end。newlib の malloc は _sbrk (syscalls.c) で _end から
 *     hw_mem_user_end() (実容量の末尾 1MB は起動 ROM の RAM) まで伸ばす
 *
 * ローダ (sdboot) が HOBICOM.SYS を 0x2000_0000 へ読んで jmp する。先頭は crt0 (.text.start)。
 * C のプリプロセッサを通す (Makefile が build/heretic.ld を作る)。
 */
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
        *(.bss*) *(COMMON)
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
    /DISCARD/ : { *(.comment) *(.debug*) *(.eh_frame*) }
}
