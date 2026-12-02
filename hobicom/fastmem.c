/* fastmem.c -- 速いメモリ (共有メモリ 0x0203_0000) へ写すもの
 *
 * hobicom-doom の hobicom/fastmem.c から写した (明るさの表を写す部分は無い)。
 *
 * DDR3 はキャッシュ 16KB を通る (書き込みは素通し)。複数 CPU で描くと、3D を描く間にキャッシュの中身が入れ替わり、
 * 1ms の割り込み (効果音を混ぜる・曲を進める) は毎回プログラムと変数を DDR3 から読み直す。DDR3 への道は全 CPU で
 * 1 本なので、1 回の読み直しが長く待たされる (実機 timedemo で割り込みが 1 フレーム 1.7 ms、1 回あたり約 60 µs)。
 * 共有メモリはキャッシュを通らず、ほかの CPU は待っている間に連絡欄を見に来るだけなので、CPU0 はほぼ待たない。
 *
 * 共有メモリの割り当て (heretic.ld.S の SHRAM と合わせる):
 *   0x0203_0000-007F  CAS.L 用 (使わない)
 *   0x0203_0080-97FF  .fast: 割り込みの関数・割り込みの表・割り込みが触る変数、効果音と曲 (sound.c / music.c) の
 *                     プログラムと変数 (音を貯める輪のバッファは除く)
 *   0x0203_9800-9BFF  smp.c の連絡欄 (最後の語は HB_CLOCK)
 *   0x0203_C000-FFFF  CPU0 のスタック 16KB (hobicom_main.c の STACK_TOP)
 */
#include <stdint.h>

/* ---- .fast: DDR3 に積んである中身を共有メモリへ。heretic_main の最初 (割り込みを入れる前、音を初期化する前) に ---- */
extern char _fast_vma[], _fast_end[], _fast_lma[];   /* heretic.ld.S (__fast_vma など) */

/* 自前のループで写す (割り込みを入れる前なので何を呼んでもよいが、DOOM の物と同じ形のまま)。-O2 はこの形のループを
 * memcpy の呼び出しに変えることがある (loop distribution) ので止める。番地と大きさは 4 の倍数 */
__attribute__((optimize("no-tree-loop-distribute-patterns")))
void fastmem_init(void)
{
    volatile uint32_t *d = (volatile uint32_t *)_fast_vma;
    const uint32_t *src = (const uint32_t *)_fast_lma;
    const uint32_t *e = (const uint32_t *)_fast_end;
    while (d < (volatile uint32_t *)e)
        *d++ = *src++;
}
