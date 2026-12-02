/* layers.c -- 3D と 2D を別のレイヤ (別のバッファ) に分ける
 *
 * hobicom-doom の hobicom/layers.c から写した (wipe の部分は無い)。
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
 *
 * 複数 CPU で描くとき (smp.c): CPU0 も元の描画ではなく描画の複製 0 で描くので、元の R_RenderPlayerView
 * (の中の R_SetupFrame) がやっていた次の 2 つをここでやる:
 *   - 画面の枠 (BorderNeedRefresh / BorderTopRefresh。複製の中の印は別物でいつも偽なので、複製は枠を描かない)
 *   - viewx / viewy / viewangle (音の位置の計算 s_sound.c が読む)
 *
 * -hbstrips N: 1 CPU のとき、N 本の等しい幅の帯に分けて順に描く (帯で崩れないかの確かめ用。r_strip.c の hb_x0 / hb_x1)
 * -hbstripcheck N: 毎フレーム「分けずに描く」と「N 本に分けて描く (複数 CPU ならその CPU の数)」の両方を描き、
 *   違う画素を数えて終わるときに出す (表示は分けた方)。違いが一番大きいフレームの両方の絵を SD の /CHKFULL.RAW と
 *   /CHKSTRIP.RAW に書く (320x200、パレットの番号。3D の範囲の外は 0)
 */
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include <stdlib.h>
#include "doomdef.h"
#include "m_argv.h"
#include "hb.h"

extern byte *I_VideoBuffer;
extern byte *ylookup[];
extern int viewwindowx, viewwindowy, scaledviewwidth, viewheight, viewwidth;
extern int hb_x0, hb_x1;          /* hobicom/r_strip.c */
extern int setblocks, viewangleoffset;
extern fixed_t viewx, viewy;
extern angle_t viewangle;
extern boolean BorderNeedRefresh, BorderTopRefresh;
extern int UpdateState;
void R_DrawViewBorder(void);
void R_DrawTopBorder(void);

int hb_rendered, hb_3d_done;
unsigned char *hb_3d_src = HB_VBUF3D;
#define USCNT    (*(volatile uint32_t *)0x0200000Cu)
#define CLR_SELF (*(volatile uint32_t *)0x0201000Cu)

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
void __real_R_RenderPlayerView(player_t *p);

static int nstrips = -1, ncheck;
static byte chk_full[HB_W * HB_H], chk_keep_full[HB_W * HB_H], chk_keep_strip[HB_W * HB_H];
static uint32_t chk_frames, chk_diff_frames, chk_diff_px, chk_max_px, chk_max_frame;

static void write_raw(const char *path, const byte *d)
{
    FILE *fp = fopen(path, "wb");
    if (fp) { fwrite(d, 1, HB_W * HB_H, fp); fclose(fp); }
}

static void strip_report(void)
{
    if (hb_smp_n() > 1)
        printf("stripcheck: %d CPUs render, %lu lump misses\n", hb_smp_n(), (unsigned long)hb_smp_miss());
    printf("stripcheck %d: %lu frames, %lu with diff, %lu px diff (max %lu/frame at frame %lu)\n", ncheck,
           (unsigned long)chk_frames, (unsigned long)chk_diff_frames, (unsigned long)chk_diff_px,
           (unsigned long)chk_max_px, (unsigned long)chk_max_frame);
    if (chk_max_px) {
        write_raw("/CHKFULL.RAW", chk_keep_full);
        write_raw("/CHKSTRIP.RAW", chk_keep_strip);
    }
}

/* 1 CPU: 3D を n 本の帯に分けて描く (n = 1 なら今までどおり 1 回) */
static void render_strips(player_t *p, int n)
{
    int k;
    for (k = 0; k < n; k++) {
        hb_x0 = viewwidth * k / n;
        hb_x1 = viewwidth * (k + 1) / n;
        __real_R_RenderPlayerView(p);
    }
    hb_x0 = 0;
    hb_x1 = 0x7fffffff;
}

/* 3D の範囲を目印で埋める (2 回で別の値。どの帯も描かない画素があれば、必ず違いとして数えられる) */
static void fill_view(byte *base, int v)
{
    int y;
    for (y = viewwindowy; y < viewwindowy + viewheight; y++)
        memset(base + y * HB_W + viewwindowx, v, scaledviewwidth);
}

/* -hbstripcheck: 分けずに描いた絵 (chk_full) と、分けて描いた絵 (1 CPU は HB_VBUF3D、複数 CPU は DDR3 の 3D の画面) を比べる */
static void setup_outside(player_t *p);
static void render_check(player_t *p)
{
    uint32_t d = 0;
    byte *b;
    int y, x;
    memset(chk_full, 0, sizeof(chk_full));
    fill_view(chk_full, 0xA5);
    if (hb_smp_n() > 1) {
        /* CPU0 の専用メモリは複製 0 が使っている (smp.c) ので、分けない絵は元の描画で DDR3 の chk_full に直接描く */
        b = hb_3d_base();
        for (y = 0; y < viewheight; y++)
            ylookup[y] = chk_full + (y + viewwindowy) * HB_W;
        render_strips(p, 1);
        for (y = 0; y < viewheight; y++)
            ylookup[y] = HB_VBUF3D + (y + viewwindowy) * HB_W;
        fill_view(b, 0x5A);
        setup_outside(p);
        hb_smp_render((struct player_s *)p, b + viewwindowy * HB_W + viewwindowx);
        hb_smp_wait();
        CLR_SELF = 0;             /* DMA が DDR3 に書いた所を CPU で読む前に */
        hb_3d_done = 1;
        hb_3d_src = b;
    } else {
        fill_view(HB_VBUF3D, 0xA5);
        render_strips(p, 1);
        for (y = viewwindowy; y < viewwindowy + viewheight; y++)
            memcpy(chk_full + y * HB_W + viewwindowx, HB_VBUF3D + y * HB_W + viewwindowx, scaledviewwidth);
        fill_view(HB_VBUF3D, 0x5A);
        render_strips(p, ncheck);
        b = HB_VBUF3D;
        hb_3d_src = HB_VBUF3D;
    }
    for (y = viewwindowy; y < viewwindowy + viewheight; y++)
        for (x = viewwindowx; x < viewwindowx + scaledviewwidth; x++)
            d += chk_full[y * HB_W + x] != b[y * HB_W + x];
    chk_frames++;
    if (d) {
        chk_diff_frames++;
        chk_diff_px += d;
        if (d > chk_max_px) {     /* 違いが一番大きいフレームの両方の絵を残す */
            chk_max_px = d;
            chk_max_frame = chk_frames;
            memcpy(chk_keep_full, chk_full, sizeof(chk_keep_full));
            memset(chk_keep_strip, 0, sizeof(chk_keep_strip));
            for (y = viewwindowy; y < viewwindowy + viewheight; y++)
                memcpy(chk_keep_strip + y * HB_W + viewwindowx, b + y * HB_W + viewwindowx, scaledviewwidth);
        }
    }
}

/* 複数 CPU: 元の R_SetupFrame がやる、描画の外に見えること (枠と、音が使う視点) */
static void setup_outside(player_t *p)
{
    if (BorderNeedRefresh) {
        if (setblocks < 10)
            R_DrawViewBorder();   /* --wrap で下の __wrap_R_DrawViewBorder (2D の 3D の範囲を塗り直す) */
        BorderNeedRefresh = false;
        BorderTopRefresh = false;
        UpdateState |= I_FULLSCRN;
    }
    if (BorderTopRefresh) {
        if (setblocks < 10)
            R_DrawTopBorder();
        BorderTopRefresh = false;
        UpdateState |= I_MESSAGES;
    }
    viewangle = p->mo->angle + viewangleoffset;
    viewx = p->mo->x;
    viewy = p->mo->y;
}

void __wrap_R_RenderPlayerView(player_t *p)
{
    uint32_t t = USCNT;
    if (nstrips < 0) {
        int i = M_CheckParmWithArgs("-hbstrips", 1);
        nstrips = i ? atoi(myargv[i + 1]) : 1;
        if ((i = M_CheckParmWithArgs("-hbstripcheck", 1)) != 0) {
            ncheck = atoi(myargv[i + 1]);
            if (ncheck < 1) ncheck = 1;
            nstrips = ncheck;
            atexit(strip_report);
        }
        if (nstrips < 1) nstrips = 1;
    }
    hb_smp_n();                   /* 最初の 1 回で描く CPU の数を決める (複数なら絵を全部読んで CPU を起こす) */
    hb_clear2d_view_start();
    if (ncheck)
        render_check(p);
    else if (hb_smp_n() > 1) {    /* 複数 CPU (smp.c)。各 CPU が自分の帯を DDR3 の 3D の画面へ送る */
        byte *b = hb_3d_base();
        setup_outside(p);
        hb_smp_render((struct player_s *)p, b + viewwindowy * HB_W + viewwindowx);
        hb_3d_done = 1;
        hb_3d_src = b;
    } else {
        render_strips(p, nstrips);
        hb_3d_src = HB_VBUF3D;
    }
    hb_clear2d_view_wait();
    hb_rendered = 1;
    hb_stat.render += USCNT - t;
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
    if (hb_3d_src != HB_VBUF3D) {
        hb_smp_wait();
        CLR_SELF = 0;             /* 複数 CPU の 3D は DMA が DDR3 に書いた */
    }
    for (y = viewwindowy; y < viewwindowy + viewheight; y++) {
        const byte *s3 = hb_3d_src + y * HB_W;
        byte *d = dst + y * HB_W;
        for (x = viewwindowx; x < viewwindowx + scaledviewwidth; x++)
            if (!d[x])
                d[x] = s3[x];
    }
}
