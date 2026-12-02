/* smp.c -- 3D の帯を複数の CPU で描く (hobicom-doom の hobicom/smp.c から写して Heretic に合わせた)
 *
 * CPU0 がゲームを進め、R_RenderPlayerView のたびに (layers.c から hb_smp_render) 全員に帯を配る。
 * CPU0 も帯 0 を描く。CPU k (0 も) は自分の描画の複製 (build/render_copies.c の hb_copies[k]、
 * Makefile が描画のファイルを名前を付け替えて複製した物) で、自分の CPU 専用メモリに帯を描き、自分の DMA で
 * DDR3 の 3D の画面 (hb_smp_dst) へ送る。CPU0 は自分の帯を描いたら待たずに戻って 2D (ステータスバー・
 * メッセージ・メニュー) を描き、全員が終わるのは hb_smp_wait で待つ。待つのは、ゲームの状態 (ほかの CPU が
 * 描きながら読んでいる) や 3D の画面に触る前: DG_DrawFrame (表示を切り替える前)、hb_composite (表示なし版の絵)、
 * R_ExecuteSetViewSize、次の hb_smp_render。ゲームを進めるのは DG_DrawFrame のあと (doomgeneric_Tick の順) なので、
 * それとは重ならない。
 *
 * 連絡は共有メモリの欄 (HB_CTL、0x0203_9800-、キャッシュを通らない)。番号 (frame) は CPU0 だけが書く。
 * CPU1 以降はフレームの頭で自分のキャッシュを捨ててから、ゲームの状態 (物体・床の高さなど、CPU0 が DDR3 に
 * 書いた物) を読む。
 * 複製の .bss (描画の途中の変数と小さい表) は CPU k の専用メモリにある (heretic.ld.S の .iramK)。DDR3 だと、
 * キャッシュがライトスルーなので書くたびに全 CPU で 1 本の DDR3 への道に並ぶ。なので複製の初期化と大きさの
 * 変更は CPU k が自分でやる (ほかの CPU からは見えない)。CPU0 も元の描画ではなく複製 0 で描く (元の描画の
 * 変数は DDR3 にあるので)。CPU0 の専用メモリは 1 CPU のときは 3D の画面全体 (HB_VBUF3D) だが、複数 CPU の
 * ときは帯の分しか要らないので、ほかの CPU と同じ並びで使う。
 *
 * 絵の読み込み: CPU1 以降は SD もゾーン (メモリ管理) も触れないので、W_CacheLumpNum を包み、
 *   読み込み済みならゾーンを触らずに返す (タグも変えない)、読むときは PU_STATIC (捨てない)。
 *   複数の CPU で描く前に、床・物体・壁の絵を全部読み、合成が要る壁のテクスチャも作っておく。
 *   CPU1 以降が読み込み済みでない絵に当たったら数えて (HB_CTL->miss)、空の絵を返す。
 *
 * 帯の幅: 前のフレームで各 CPU が帯を描くのにかかった時間から、次のフレームの帯の境目を決め直す (rebalance)。
 *   壁や物体の多い所は重いので、等分だと重い帯の CPU を全員が待つ。CPU1 以降はタイマーが見えないので、描き終えた
 *   時刻は CPU0 の 1ms の割り込みが共有メモリに写す時計 (hb.h の HB_CLOCK) で残す。CPU0 は帯のあとに 2D も描くので、
 *   その分だけ CPU0 の帯を細くする。
 *
 * -hbcpus N: 描く CPU の数 (既定: いる CPU 全部、複製の数まで)。1 なら今までどおり CPU0 だけ。
 * -hbnobal:  帯の幅を等分のまま変えない (比べる用)
 */
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "doomdef.h"
#include "m_argv.h"
#include "r_local.h"
#include "w_wad.h"
#include "z_zone.h"
#include "hb.h"
#include "iocs.h"
#include "render_copies.h"

typedef volatile uint32_t vu32;

#define CPUID         (*(vu32 *)0x02010000u)
#define CPU_PRESENT   (*(vu32 *)0x02010004u)
#define CLR_ALL       (*(vu32 *)0x02010008u)
#define CLR_SELF      (*(vu32 *)0x0201000Cu)
#define MB_PC(n)      (*(vu32 *)(0x02020000u + (n) * 0x10u))
#define MB_GO(n)      (*(vu32 *)(0x02020004u + (n) * 0x10u))
#define TMR_US        (*(vu32 *)0x0200000Cu)

#define DMA_DST     (*(vu32 *)0x0B000300u)
#define DMA_SIZE    (*(vu32 *)0x0B000304u)
#define DMA_STRIDE  (*(vu32 *)0x0B000308u)
#define DMA_CTRL    (*(vu32 *)0x0B000314u)
#define DMA_STATUS  (*(vu32 *)0x0B000318u)
#define DMA_SRC     (*(vu32 *)0x0B000320u)
#define DMA_SSTRIDE (*(vu32 *)0x0B000324u)
#define DMA_KEYCOL  (*(vu32 *)0x0B000328u)

#define MAXRCPU HB_NCOPIES

/* 共有メモリの連絡欄 (0x0203_9800-0x0203_9BFF。最後の語は HB_CLOCK) */
struct hb_ctl {
    uint32_t frame;               /* CPU0 が進める。CPU k はこれが変わったら描く */
    uint32_t player;              /* player_t * */
    uint32_t dst;                 /* 3D の画面 (DDR3、行の間隔 320) の 3D の範囲の左上 */
    uint32_t x0[MAXRCPU], x1[MAXRCPU];   /* 帯 (3D の範囲の列の番号) */
    uint32_t done[MAXRCPU];       /* CPU k が描き終えた frame */
    uint32_t alive[MAXRCPU];      /* CPU k が起きた印 */
    uint32_t end[MAXRCPU];        /* CPU k が帯を送り終えたときの HB_CLOCK */
    uint32_t miss;                /* CPU1 以降が読み込み済みでない絵に当たった回数 */
    uint32_t vgen;                /* 画面の大きさを変えた回数 (CPU k は変わったら自分の複製の大きさを変える) */
    uint32_t vblocks, vdetail;    /* そのときの setblocks / setdetail */
};
#define HB_CTL ((volatile struct hb_ctl *)0x02039800u)

int hb_nrender = -1;              /* 描く CPU の数 (-1 = まだ決めていない) */
static uint32_t st_frames, st_fin[MAXRCPU], st_last[MAXRCPU], st_early[MAXRCPU], st_w[MAXRCPU];   /* hb_smp_report */
int hb_clock_on;                  /* HB_CLOCK が進んでいる (hobicom_main.c が 1ms の割り込みを入れたら 1) */
static int bal_off;               /* -hbnobal */
static int bal_vw, bal_n;         /* bx を決めたときの viewwidth と CPU の数 (変わったら等分からやり直す) */
static uint32_t bx[MAXRCPU + 1];  /* 帯の境目 (3D の範囲の列の番号)。CPU k は [bx[k], bx[k+1]) */
static uint32_t wait_f, wait_t, wait_c0;   /* hb_smp_wait で待つ frame (0 = なし)、配った時刻、CPU0 の帯の時間 */
unsigned char *hb_smp_dst;        /* このフレームの 3D の画面 (hb_smp_render の間) */

extern int setblocks, setdetail;
extern byte *translationtables;

void hb_noop(void) { }            /* 複製の NetUpdate の行き先 (Makefile の名前の付け替え) */

/* ---- 絵の読み込み (W_CacheLumpNum などを包む) ---- */
void *__real_W_CacheLumpNum(int lumpnum, int tag);
static byte dummy_lump[4096] __attribute__((aligned(4)));

void *__wrap_W_CacheLumpNum(int lumpnum, int tag)
{
    (void)tag;
    if ((unsigned)lumpnum < numlumps && lumpinfo[lumpnum].cache)
        return lumpinfo[lumpnum].cache;
    if (CPUID != 0) {
        HB_CTL->miss++;
        return dummy_lump;
    }
    return __real_W_CacheLumpNum(lumpnum, PU_STATIC);
}

void *__wrap_W_CacheLumpName(char *name, int tag)
{
    return __wrap_W_CacheLumpNum(W_GetNumForName(name), tag);
}

/* 読み込んだ絵は捨てない (ゾーンは 64MB、HERETIC.WAD は 14MB)。W_ReleaseLumpNum は PU_CACHE に下げるだけの関数 */
void __wrap_W_ReleaseLumpNum(int lumpnum) { (void)lumpnum; }
void __wrap_W_ReleaseLumpName(char *name) { (void)name; }

extern int firstflat, numflats, firstspritelump, numspritelumps, numtextures;
extern int *texturewidthmask;

/* 床・物体・壁の絵を全部読み、合成が要る壁のテクスチャも作る (R_GetColumn が最初の 1 回に作る)。CPU0 で 1 回 */
static void preload_all(void)
{
    int i, c;
    uint32_t t = TMR_US;
    printf("hbsmp: preload flats %d sprites %d textures %d\n", numflats, numspritelumps, numtextures);
    for (i = 0; i < numflats; i++)
        __wrap_W_CacheLumpNum(firstflat + i, PU_STATIC);
    for (i = 0; i < numspritelumps; i++)
        __wrap_W_CacheLumpNum(firstspritelump + i, PU_STATIC);
    for (i = 0; i < numtextures; i++)
        for (c = 0; c <= texturewidthmask[i]; c++)
            R_GetColumn(i, c);
    printf("hbsmp: preload %lu ms\n", (unsigned long)((TMR_US - t) / 1000u));
}

/* ---- CPU1 以降 ---- */
void call_on_stack(void (*fn)(void), uint32_t sp);     /* hobicom_main.c */
/* CPU 専用メモリの並び (複数 CPU で描くとき、CPU0 も同じ) */
#define WORKER_BUF   ((byte *)0x01000000u)              /* 帯 (32KB まで。rebalance が幅を抑える) */
#define WORKER_CMAP  ((byte *)0x01008000u)              /* 明るさの表 (8,704 バイトまで) */
#define WORKER_DATA     ((byte *)0x0100A200u)           /* 自分の複製の .bss (heretic.ld.S の .iramK。IRAM_DATA_OFF) */
#define WORKER_DATA_END ((byte *)0x0100F000u)           /* (IRAM_DATA_END) */
#define WORKER_STACK 0x01010000u                        /* 上の端から下へ (4KB。使うのは 1KB 弱。CPU0 は帯を描く間) */
static int cmap_len;              /* 明るさの表を CPU 専用メモリへ写す長さ (0 = 写さず共有メモリの物を引く) */

/* 自分の複製の .bss を 0 にし、明るさの表を写して、複製を初期化する (CPU k が自分で。複製の .bss は自分の
 * 専用メモリにあり、ほかの CPU からは見えない)。CPU1 以降は CPU0 の DDR3 の変数をそのまま読む (起こす前に CPU0 が
 * 全部のキャッシュを捨てた) */
static void copy_init(const struct hb_copy *cp, int blocks, int detail)
{
    memset(WORKER_DATA, 0, (size_t)(WORKER_DATA_END - WORKER_DATA));
    if (cmap_len)
        memcpy(WORKER_CMAP, colormaps, (size_t)cmap_len);
    cp->init(sprites, numsprites, translationtables, cmap_len ? WORKER_CMAP : colormaps, blocks, detail);
}

/* 帯 [x0, x1) (3D の範囲の列の番号) を複製 cp で自分の専用メモリに描き、自分の DMA で dst (3D の画面の 3D の
 * 範囲の左上、行の間隔 320) へ送る */
static void strip_render(const struct hb_copy *cp, void *player, uint32_t x0, uint32_t x1, uint32_t dst)
{
    uint32_t X0, sw;
    cp->render(player, (int)x0, (int)x1, WORKER_BUF);
    X0 = x0 << *cp->detailshift;
    sw = (x1 << *cp->detailshift) - X0;
    DMA_DST     = dst + X0;
    DMA_SIZE    = ((uint32_t)*cp->viewheight << 16) | (sw / 2u);
    DMA_STRIDE  = HB_W;
    DMA_SRC     = (uint32_t)WORKER_BUF;
    DMA_SSTRIDE = sw;
    DMA_KEYCOL  = 0;
    DMA_CTRL    = (2u << 1) | 1u;
    while (DMA_STATUS & 1u) { }
}

static void worker_main(void) __attribute__((noreturn));
static void worker_main(void)
{
    uint32_t k = CPUID, last;
    const struct hb_copy *cp = &hb_copies[k];
    volatile struct hb_ctl *ctl = HB_CTL;
    uint32_t vgen;
    copy_init(cp, (int)ctl->vblocks, (int)ctl->vdetail);
    vgen = ctl->vgen;
    last = ctl->frame;
    ctl->alive[k] = 1;
    for (;;) {
        uint32_t f, x0, x1;
        /* 待つ間は共有メモリを読む回数を減らす (読みに行くと、CPU0 の共有メモリの読み書き (スタック・明るさの表) を
         * 待たせる)。1024 回の nop は約 22 µs (46 MHz) で、起きるのがその分遅れるだけ */
        while ((f = ctl->frame) == last) {
            int d;
            for (d = 0; d < 1024; d++) __asm__ volatile ("nop");
        }
        last = f;
        CLR_SELF = 0;             /* CPU0 が DDR3 に書いたゲームの状態を読む前に、自分のキャッシュを捨てる */
        if (ctl->vgen != vgen) {
            vgen = ctl->vgen;
            cp->setviewsize((int)ctl->vblocks, (int)ctl->vdetail);
        }
        x0 = ctl->x0[k];
        x1 = ctl->x1[k];
        if (x1 > x0)
            strip_render(cp, (void *)ctl->player, x0, x1, ctl->dst);
        ctl->end[k] = HB_CLOCK;
        ctl->done[k] = f;
    }
}

static void worker_entry(void)
{
    call_on_stack(worker_main, WORKER_STACK);
}

/* ---- CPU0 ---- */
static int copies_ready;

static void smp_start(void)
{
    int i, n = 0;
    uint32_t pres = CPU_PRESENT, t0;
    for (n = 0; n < MAXRCPU && ((pres >> n) & 1u); n++) { }
    if ((i = M_CheckParmWithArgs("-hbcpus", 1)) != 0 && atoi(myargv[i + 1]) < n)
        n = atoi(myargv[i + 1]);
    if (n < 1) n = 1;
    hb_nrender = n;
    printf("hbsmp: %d CPUs render\n", n);
    if (n == 1)
        return;
    preload_all();
    /* -hbcmapshr: 明るさの表を写さず、全員が共有メモリの物を引く (比べる用) */
    cmap_len = M_CheckParm("-hbcmapshr") ? 0 : W_LumpLength(W_GetNumForName("COLORMAP"));
    if (cmap_len > 0x2200) cmap_len = 0;
    printf("hbsmp: colormaps %s\n", cmap_len ? "in each CPU's RAM" : "shared");
    bal_off = M_CheckParm("-hbnobal") != 0;
    copy_init(&hb_copies[0], setblocks, setdetail);     /* CPU0 の専用メモリの 3D の画面 (HB_VBUF3D) はここから使わない */
    copies_ready = 1;
    memset((void *)HB_CTL, 0, sizeof(struct hb_ctl));
    HB_CTL->vblocks = (uint32_t)setblocks;
    HB_CTL->vdetail = (uint32_t)setdetail;
    CLR_ALL = 0;                  /* 起こす前に全部のキャッシュを捨てる (CPU1 以降は CPU0 が DDR3 に書いた物を読む) */
    for (i = 1; i < n; i++) {
        MB_GO(i) = 0;
        MB_PC(i) = (uint32_t)worker_entry;
        MB_GO(i) = 1;
    }
    t0 = TMR_US;
    for (i = 1; i < n; i++)
        while (!HB_CTL->alive[i])
            if (TMR_US - t0 > 1000000u) { printf("hbsmp: CPU%d did not start\n", i); hb_nrender = i; break; }
    /* 上のメッセージはテキスト面 (画面の一番手前) に出る。ここは最初の絵を出した後なので消し直す (UART には残る) */
    iocs_cls();
}

/* 画面の大きさが変わったら複製にも (CPU0 がフレームの間に呼ぶ。複製 0 は CPU0 がここで。CPU1 以降は待っていて、
 * 次のフレームの頭で vgen が変わったのを見て自分の複製の大きさを変える) */
void __real_R_ExecuteSetViewSize(void);
void __wrap_R_ExecuteSetViewSize(void)
{
    hb_smp_wait();
    __real_R_ExecuteSetViewSize();
    if (copies_ready) {
        hb_copies[0].setviewsize(setblocks, setdetail);
        HB_CTL->vblocks = (uint32_t)setblocks;
        HB_CTL->vdetail = (uint32_t)setdetail;
        HB_CTL->vgen++;
    }
}

/* CPU0 の帯は自分の専用メモリのスタックで描く (CPU0 のスタックはふだん共有メモリにあり、ほかの CPU と取り合う。
 * 複数 CPU のときは専用メモリの上の端がほかの CPU と同じく空いている) */
static void *c0_player;
static uint32_t c0_dst;
static void cpu0_strip(void)
{
    strip_render(&hb_copies[0], c0_player, bx[0], bx[1], c0_dst);
}

/* 3D を全員で描く。dst = 3D の画面 (行の間隔 320) の 3D の範囲の左上。CPU0 も帯 0 をほかの CPU と同じように
 * 複製 0 で描いて送る */
void hb_smp_render(struct player_s *p, unsigned char *dst)
{
    volatile struct hb_ctl *ctl = HB_CTL;
    int k, n = hb_nrender;
    uint32_t f, t;
    hb_smp_wait();
    if (bal_vw != viewwidth || bal_n != n) {      /* 最初と、画面の大きさが変わったら等分 */
        for (k = 0; k <= n; k++)
            bx[k] = (uint32_t)(k == n ? viewwidth : (viewwidth * k / n) & ~1);
        bal_vw = viewwidth;
        bal_n = n;
    }
    for (k = 0; k < n; k++) {
        ctl->x0[k] = bx[k];
        ctl->x1[k] = bx[k + 1];
    }
    ctl->player = (uint32_t)p;
    ctl->dst = (uint32_t)dst;
    f = ctl->frame + 1;
    t = TMR_US;
    ctl->frame = f;               /* 最後に書く (CPU1 以降はこれを見て動き出す) */

    c0_player = p;
    c0_dst = (uint32_t)dst;
    call_on_stack(cpu0_strip, WORKER_STACK);
    wait_f = f;
    wait_t = t;
    wait_c0 = TMR_US - t;
}

/* 次のフレームの帯の境目を決める。T[k] = CPU k が帯を描くのにかかった µs、extra0 = CPU0 が帯のあと待ち始めるまで
 * (2D を描いた時間)。帯の中では重さが一様だとして、全員が同じ時刻に終わる境目を求める (CPU0 は extra0 の分だけ
 * 軽く)。CPU の速さの違いも重さに入るので、繰り返すと終わる時刻がそろう。毎フレームの揺れを抑えるため、
 * 境目は求めた所との半分だけ動かす */
#define BAL_MINW 4                /* 帯の幅の下限 (列) */
#define BAL_MAXPX ((uint32_t)(WORKER_CMAP - WORKER_BUF))   /* 帯の画素数の上限 (帯のバッファ) */
static void rebalance(const uint32_t *T, uint32_t extra0)
{
    int n = hb_nrender, j, k;
    uint32_t tot = extra0, tgt, want, acc, nb[MAXRCPU + 1];
    uint32_t maxw = (BAL_MAXPX / (uint32_t)viewheight >> detailshift) & ~1u;   /* 帯の幅の上限 (列) */
    if (viewwidth < n * BAL_MINW || (uint32_t)viewwidth > n * maxw) return;
    for (k = 0; k < n; k++) tot += T[k];
    tgt = tot / (uint32_t)n;      /* 全員がそろって終わる時刻 */
    nb[0] = 0;
    nb[n] = (uint32_t)viewwidth;
    want = 0;
    acc = 0;
    k = 0;
    for (j = 1; j < n; j++) {
        uint32_t w, x;
        want += j == 1 ? (tgt > extra0 ? tgt - extra0 : 0) : tgt;   /* 境目 j までの重さ */
        while (k < n - 1 && acc + T[k] <= want) acc += T[k++];
        w = bx[k + 1] - bx[k];
        x = bx[k] + (T[k] ? (want - acc) * w / T[k] : w);
        if (x > bx[k + 1]) x = bx[k + 1];
        nb[j] = ((bx[j] + x + 1u) / 2u) & ~1u;
    }
    for (j = 1; j < n; j++) {     /* 左から: 幅の下限と上限 */
        if (nb[j] < nb[j - 1] + BAL_MINW) nb[j] = nb[j - 1] + BAL_MINW;
        if (nb[j] > nb[j - 1] + maxw) nb[j] = nb[j - 1] + maxw;
    }
    for (j = n - 1; j >= 1; j--) {    /* 右から */
        if (nb[j] + BAL_MINW > nb[j + 1]) nb[j] = nb[j + 1] - BAL_MINW;
        if (nb[j] + maxw < nb[j + 1]) nb[j] = nb[j + 1] - maxw;
    }
    for (j = 1; j < n; j++) bx[j] = nb[j];
}

/* ほかの CPU が帯を送り終わるのを待つ (hb_smp_render のあと最初の 1 回だけ待ち、あとは何もしない)。
 * 各 CPU が帯を描くのにかかった時間を記録し (CPU1 以降は HB_CLOCK で残した時刻から。時計がなければ、CPU0 が
 * 終わったのを見つけた時刻から)、次のフレームの帯の境目を決める */
void hb_smp_wait(void)
{
    volatile struct hb_ctl *ctl = HB_CTL;
    uint32_t f = wait_f, t0 = TMR_US, t1, w, pend = 0, T[MAXRCPU];
    int k, n = hb_nrender, last = 0;
    if (!f) return;
    w = t0 - wait_t;
    for (k = 1; k < n; k++) pend |= 1u << k;
    while (pend) {
        uint32_t now = TMR_US - wait_t;
        for (k = 1; k < n; k++)
            if ((pend >> k & 1u) && ctl->done[k] == f) {
                T[k] = now;
                if (now - w < 20u) st_early[k]++;     /* 最初の見回りで見つかった */
                last = k;
                pend &= ~(1u << k);
            }
    }
    t1 = TMR_US;
    T[0] = wait_c0;
    if (hb_clock_on)              /* 時計は 1ms ごとなので、平均で 0.5 ms 遅れて見える */
        for (k = 1; k < n; k++) {
            int32_t d = (int32_t)(ctl->end[k] - wait_t) + 500;
            T[k] = d > 0 ? (uint32_t)d : 0;
        }
    for (k = 0; k < n; k++) {
        st_fin[k] += T[k];
        st_w[k] += bx[k + 1] - bx[k];
    }
    st_last[last]++;
    st_frames++;
    hb_stat.wait3d += t1 - t0;
    wait_f = 0;
    if (hb_clock_on && !bal_off)
        rebalance(T, w - wait_c0);
}

/* 終わるときに出す (hobicom_main.c の show_text_only から)。1 フレームあたり、配ってから帯を送り終えるまでの
 * ms (時計がなければ CPU0 が見つけた時刻なので、待ち始める前に終わっていた分は待ち始めの時刻に見える)、
 * 最後に終わった割合 (last、CPU0 = 誰も待たなかった)、待ち始めたときにもう終わっていた割合 (early)、帯の幅の
 * 平均 (列) */
void hb_smp_stat_reset(void)
{
    memset(st_fin, 0, sizeof(st_fin));
    memset(st_last, 0, sizeof(st_last));
    memset(st_early, 0, sizeof(st_early));
    memset(st_w, 0, sizeof(st_w));
    st_frames = 0;
}

void hb_smp_report(uint32_t frames)
{
    int k;
    (void)frames;
    if (hb_nrender < 2 || !st_frames) return;
    printf("hbsmp: %lu frames, %s, ms to finish / last%% / early%% / width\n", (unsigned long)st_frames,
           !hb_clock_on ? "equal strips (no clock)" : bal_off ? "equal strips" : "balanced strips");
    for (k = 0; k < hb_nrender; k++) {
        uint32_t per = (uint32_t)(((uint64_t)st_fin[k] * 10u / st_frames + 500u) / 1000u);   /* 0.1 ms */
        printf(" CPU%-2d %3lu.%lu %3lu %3lu %3lu%s", k, (unsigned long)(per / 10u), (unsigned long)(per % 10u),
               (unsigned long)(st_last[k] * 100u / st_frames), (unsigned long)(st_early[k] * 100u / st_frames),
               (unsigned long)((st_w[k] + st_frames / 2u) / st_frames), (k & 1) ? "\n" : " |");
    }
    if (hb_nrender & 1) printf("\n");
}

/* 描く CPU の数を決める (最初の R_RenderPlayerView で。preload などもここ) */
int hb_smp_n(void)
{
    if (hb_nrender < 0)
        smp_start();
    return hb_nrender;
}

uint32_t hb_smp_miss(void) { return HB_CTL->miss; }
