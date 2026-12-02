/* r_hbsmp.c -- 描画のファイル (r_bsp / r_segs / r_plane / r_things / r_draw / r_main / m_fixed / r_strip) と
 * 一緒にまとめて、CPU ごとに名前を付け替えて複製する部分 (Makefile の render_all.o → render_K.o)。
 * doom-hobicom の hobicom/r_hbsmp.c から写して Heretic に合わせた。
 *
 * この中の名前 (sprites、ylookup、R_RenderPlayerView など) は、複製では hbK_ の付いた、その複製の物を指す。
 * なので、ここの関数は「その複製の描画の状態」を触る。元 (CPU0) の値は引数で受け取る。
 * 呼ぶのは hobicom/smp.c (複製の表 build/render_copies.c から)。
 *
 * DOOM と違うところ: スペクターのゆらぎ (fuzzoffset) は無い (Heretic の半透明は tinttable を引く、共有)。
 * 空の表 (skyflatnum など) は複製ごとに R_InitSkyMap で作る。面ごとに変わる skytexture は複製でも元の物を見る
 * (mkcopies.sh が名前を付け替えずに残す)。
 */
#include <string.h>
#include "doomdef.h"
#include "r_local.h"

extern int hb_x0, hb_x1;
extern byte *ylookup[];
extern int columnofs[];
extern int hb_colstride;          /* r_draw.c: 縦 1 列で次の行へ進む量 */
extern short negonearray[];
extern int setblocks, setdetail;
extern byte *translationtables;
void R_InitLightTables(void);
void R_InitSkyMap(void);
void R_ExecuteSetViewSize(void);

/* 明るさの表。複製の中の colormaps はみなこれを指す (mkcopies.sh が名前を付け替える)。CPU の専用メモリに
 * 写した物 (smp.c の copy_init が写す) */
byte *hb_lcolormaps;

/* 初期化 (CPU K が起きてすぐ自分で呼ぶ。複製の .bss は CPU K の専用メモリにある、heretic.ld.S)。物体の表と色の置き換え表は
 * 元と同じ物を指す。cmap = 明るさの表の番地 */
void hb_copy_init(spritedef_t *spr, int nspr, byte *trans, byte *cmap, int blocks, int detail)
{
    int i;
    hb_lcolormaps = cmap;
    sprites = spr;
    numsprites = nspr;
    translationtables = trans;
    for (i = 0; i < SCREENWIDTH; i++)
        negonearray[i] = -1;          /* R_InitSprites がやること */
    R_InitLightTables();
    R_InitSkyMap();
    setblocks = blocks;
    setdetail = detail;
    R_ExecuteSetViewSize();
}

static int cur_sw = -1, cur_x0 = -1, cur_vh = -1;   /* hb_copy_render が ylookup / columnofs を作ったときの帯 */

/* 画面の大きさが変わったとき (CPU K が、CPU0 が大きさを変えたあとの最初のフレームの頭で呼ぶ)。R_ExecuteSetViewSize は
 * ylookup / columnofs を画面向けに作り直すので、次の hb_copy_render で帯向けに作り直させる */
void hb_copy_setviewsize(int blocks, int detail)
{
    setblocks = blocks;
    setdetail = detail;
    R_ExecuteSetViewSize();
    cur_sw = cur_x0 = cur_vh = -1;
}

/* 帯 [x0, x1) (3D の範囲の列の番号) を、buf (帯の幅 × viewheight、行の間隔 = 帯の幅) に描く。
 * 画素の番地は ylookup[y] + columnofs[x] で決まり (r_draw.c)、縦 1 列は hb_colstride ずつ進むので、その 3 つを
 * 帯のバッファ向けにする */
void hb_copy_render(struct player_s *player, int x0, int x1, byte *buf)
{
    int i;
    int X0 = x0 << detailshift, X1 = x1 << detailshift, sw = X1 - X0;
    if (sw != cur_sw || viewheight != cur_vh)
        for (i = 0; i < viewheight; i++)
            ylookup[i] = buf + i * sw;
    if (X0 != cur_x0 || sw != cur_sw)
        for (i = X0; i < X1; i++)
            columnofs[i] = i - X0;
    cur_sw = sw;
    cur_x0 = X0;
    cur_vh = viewheight;
    hb_colstride = sw;
    hb_x0 = x0;
    hb_x1 = x1;
    R_RenderPlayerView((player_t *)player);
}
