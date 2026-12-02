/* layers.c -- 3D と 2D を別のレイヤ (別のバッファ) に分ける
 *
 * doom-hobicom の hobicom/layers.c から写した (帯に分けて描く部分と wipe はまだ / 無い)。
 *
 * 3D (R_RenderPlayerView) は CPU 専用メモリ (HB_VBUF3D) に描き、DG_DrawFrame が DMA でレイヤ 0 へ送る。
 * 2D (V_ 系の関数: ステータスバー・メッセージ・メニュー・タイトル・自動地図・画面の枠) は I_VideoBuffer (DDR3) に描き、
 * それをレイヤ 1 (手前、8bpp、インデックス 0 = 透明) へ送る。合成はビデオがやる。
 * 複数 CPU で 3D を帯に分けて描くとき、各 CPU は 3D だけを送ればよく、2D を重ねる順番を気にしなくてよい。
 *
 * Heretic の関数を --wrap で包む (本体は書き換えない):
 *   R_InitBuffer        3D の描き先 (ylookup) を HB_VBUF3D に向け直す。columnofs はそのまま (画面と同じ並び)
 *   R_RenderPlayerView  描く前に 2D の 3D の範囲を消し始め (Heretic は「3D が上書きする」ことでメッセージや
 *                       メニューを消しているので)、描いたあと消し終わるのを待つ。hb_rendered を立てる
 *   R_DrawViewBorder / R_DrawTopBorder
 *                       (DOOM に無い) 画面を小さくしたときの枠。R_RenderPlayerView の中 (R_SetupFrame) で、
 *                       3D の範囲も含めて床の模様で塗ってから枠を描く (3D があとで上書きする前提)。
 *                       消すのを待ってから描き、描いたあと 3D の範囲を消し直す
 *
 * Heretic には DOOM の wipe (画面が溶ける切り替え) が無いので、wipe の前後の絵の合成は要らない。
 */
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include "doomtype.h"
#include "hb.h"

extern byte *I_VideoBuffer;
extern byte *ylookup[];
extern int viewwindowx, viewwindowy, scaledviewwidth, viewheight;

int hb_rendered;

/* ---- 3D の描き先 ---- */
void __real_R_InitBuffer(int width, int height);
void __wrap_R_InitBuffer(int width, int height)
{
    int i;
    __real_R_InitBuffer(width, height);
    for (i = 0; i < height; i++)
        ylookup[i] = HB_VBUF3D + (i + viewwindowy) * HB_W;
}

/* ---- 3D を描く ---- */
struct player_s;
void __real_R_RenderPlayerView(struct player_s *p);
void __wrap_R_RenderPlayerView(struct player_s *p)
{
    hb_clear2d_view_start();
    __real_R_RenderPlayerView(p);
    hb_clear2d_view_wait();
    hb_rendered = 1;
}

/* ---- 画面の枠 (R_RenderPlayerView の中から呼ばれる) ---- */
void __real_R_DrawViewBorder(void);
void __wrap_R_DrawViewBorder(void)
{
    hb_clear2d_view_wait();
    __real_R_DrawViewBorder();
    hb_clear2d_view_start();
}

void __real_R_DrawTopBorder(void);
void __wrap_R_DrawTopBorder(void)
{
    hb_clear2d_view_wait();
    __real_R_DrawTopBorder();
    hb_clear2d_view_start();
}

/* ---- 合成 (ハードと同じ規則) ---- */
void hb_composite(unsigned char *dst, int with3d)
{
    const byte *b2 = I_VideoBuffer;
    int y, x;
    memcpy(dst, b2, HB_W * HB_H);
    if (!with3d)
        return;
    for (y = viewwindowy; y < viewwindowy + viewheight; y++) {
        const byte *s3 = HB_VBUF3D + y * HB_W;
        byte *d = dst + y * HB_W;
        for (x = viewwindowx; x < viewwindowx + scaledviewwidth; x++)
            if (!d[x])
                d[x] = s3[x];
    }
}
