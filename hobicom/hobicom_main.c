/* hobicom_main.c -- ほびこん用の doomgeneric のバックエンド (Heretic)。DG_* と main
 *
 * hobicom-doom の hobicom/doomgeneric_hobicom.c から写した物。3D を複数 CPU で描くのは smp.c。
 *
 *   普通 (既定)   3D はレイヤ 0、2D (ステータスバー・メッセージ・メニュー・タイトル・枠など) はレイヤ 1
 *                (手前、インデックス 0 = 透明)。どちらも 8bpp、パレットは両方のレイヤに同じ 256 色。
 *                3D は CPU 専用メモリ (HB_VBUF3D、待ちなし) に描き (layers.c が ylookup を向け直す)、
 *                2D は I_VideoBuffer = 表示しない作業用のバッファ (DDR3) に描く。1 フレームごとに DMA で
 *                DDR3 の裏の画面 (320x240 の上下 20 行の帯の間) へ送り、帰線の割り込みでレイヤ 0 / 1 の BASE を
 *                裏に切り替える (3 枚: 表示中・予約・描いている途中)。3D を描かなかったフレーム (タイトル・
 *                自動地図・幕間など) はレイヤ 1 だけを不透明で出す。
 *                縦 1.2 倍 (原作の 4:3): ラスタ割り込みでライン 6k+2 ごとに SCRY を 1 戻す。-hbnostretch で等倍
 *                (上下に黒い帯。レイヤ 2 のマスクで塞ぐ)。キーは KBD の make/break FIFO、FC パッドも読む
 *   -DHEADLESS    表示も入力も無し。毎フレーム 3D と 2D を合成した絵 (hb_composite、ハードと同じ規則) の
 *                ハッシュを取り、終わったらフレーム数とハッシュを出す。時刻は呼ばれるたびに 1ms 進む偽物なので、
 *                -timedemo は毎回同じフレーム列になる (実機と QEMU の突き合わせ用。同じ .SYS どうしで比べる)
 *
 * 引数: SD のルートに HERETIC.ARG があれば、その中身を空白・改行で分けて引数にする
 * (例 "-iwad /HERETIC1.WAD -timedemo demo1")。無ければ既定 (-iwad /HERETIC1.WAD、HEADLESS はそれに
 * -timedemo demo1 -nosound -nomusic)。
 */
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "doomgeneric.h"
#include "doomkeys.h"
#include "i_video.h"
#include "m_argv.h"
#include "iocs.h"
#include "hwmap.h"
#include "hb.h"

typedef volatile uint32_t vu32;

#define SCR_W  320u
#define SCR_H  200u
#define FB_W   320u
#define FB_H   240u
#define BAND   ((FB_H - SCR_H) / 2u)                /* 上下の帯 20 行 */

/* 共有メモリ (.fast、hobicom/fastmem.c) に置く: 1ms の割り込みが触る物。DDR3 はキャッシュ越しで、複数 CPU で描く間は
 * 割り込みのたびに読み直しになり、全 CPU で 1 本の DDR3 への道で待たされる */
#define FAST     __attribute__((section(".fast.data")))
#define FASTCODE __attribute__((section(".fast.text")))

struct hb_stat hb_stat FAST;      /* 1 フレームの内訳 (表示なし版は数えるだけで出さない) */

extern int gametic;
extern int viewwindowx, viewwindowy, scaledviewwidth, viewheight;   /* 3D の範囲 (r_draw.c / r_main.c) */

#ifdef HEADLESS
/* ======================================================================
 * 表示なし: フレームごとのハッシュ (FNV-1a)
 * ====================================================================== */
static uint8_t buf2d[HB_W * HB_H];                 /* 2D (I_VideoBuffer) */
static uint8_t asm3d[HB_W * HB_H] __attribute__((aligned(16)));   /* 複数 CPU の 3D の組み上げ先 */
unsigned char *DG_VideoBuffer(void) { return buf2d; }
unsigned char *hb_3d_base(void) { return asm3d; }

void hb_clear2d_view_start(void)
{
    int y;
    for (y = viewwindowy; y < viewwindowy + viewheight; y++)
        memset(buf2d + y * HB_W + viewwindowx, 0, scaledviewwidth);
}
void hb_clear2d_view_wait(void) { }

static uint32_t frames, hash = 2166136261u;
static uint32_t fake_ms;

static void report(void)
{
    printf("HEADLESS frames=%lu gametic=%d hash=%08lx\n", (unsigned long)frames, gametic, (unsigned long)hash);
}

void DG_Init(void) { atexit(report); }

void DG_DrawFrame(void)
{
    static uint8_t comp[HB_W * HB_H];
    unsigned int i;
    hb_composite(comp, hb_rendered);
    for (i = 0; i < HB_W * HB_H; i++) { hash ^= comp[i]; hash *= 16777619u; }
    hb_rendered = hb_3d_done = 0;
    frames++;
    {   /* -hbdump N: N 枚目の合成した絵 (320x200、パレットの番号) を SD の /FRAME.RAW に書く (絵の違いを調べる用) */
        static int dumpf = -1;
        if (dumpf < 0) {
            int a = M_CheckParmWithArgs("-hbdump", 1);
            dumpf = a ? atoi(myargv[a + 1]) : 0;
        }
        if (dumpf && frames == (uint32_t)dumpf) {
            FILE *fp = fopen("/FRAME.RAW", "wb");
            if (fp) { fwrite(comp, 1, sizeof(comp), fp); fclose(fp); }
        }
    }
    {   /* -hbhashevery N: N フレームごとにハッシュを出す (既定 500。違い始めるフレームを探す用) */
        static int every = -1;
        if (every < 0) {
            int a = M_CheckParmWithArgs("-hbhashevery", 1);
            every = a ? atoi(myargv[a + 1]) : 500;
            if (every < 1) every = 500;
        }
        if ((frames % (uint32_t)every) == 0) printf("F %lu %08lx\n", (unsigned long)frames, (unsigned long)hash);
    }
}

void DG_SleepMs(uint32_t ms) { fake_ms += ms; }
uint32_t DG_GetTicksMs(void) { fake_ms += 1; return fake_ms; }
int DG_GetKey(int *pressed, unsigned char *key) { (void)pressed; (void)key; return 0; }

static const char *const default_args[] = {
    "heretic", "-iwad", "/HERETIC1.WAD", "-timedemo", "demo1", "-nosound", "-nomusic"
};

#else
/* ======================================================================
 * 普通: レイヤ 0 = 3D、レイヤ 1 = 2D (どちらも 8bpp)
 * ====================================================================== */
#define GLYR        ((vu32 *)0x0B000200u)   /* レイヤ n = GLYR[n*8 + k]: BASE / STRIDE / VHEIGHT / SCRX / SCRY / KEYCOL */
#define GCOM        ((vu32 *)0x0B000280u)   /* CTRL / BACKDROP */
#define PAL8        ((vu32 *)0x0B010000u)   /* 8bpp パレット。番地 {レイヤ[1:0], idx[7:0]}、下位 16bit = RGB565 */
#define LINECMP     GCOM[4]                 /* 共通 +0x10 */

/* CTRL: [3:0] 表示 [7:4] 透過を使う (8bpp はインデックス 0) [15:8] モード欄 (レイヤ n は [9+2n:8+2n]、01 = 8bpp)。
 * レイヤ 2 は上下の帯を黒で塞ぐマスク (帯の行 = 1、ほかは 0 = 透明)。Heretic はダメージやアイテムでパレット全体を
 * 色づけするので、レイヤ 0 のパレットの 0 番で塗った帯まで色が付く。レイヤ 2 のパレット (1 番 = 黒) は書き換えない */
#define CTRL_MODES   ((1u << 8) | (1u << 10) | (1u << 12))
#define CTRL_MASK    (0x04u | (1u << 6))                    /* レイヤ 2 を表示、インデックス 0 が透明 */
#define CTRL_3D_2D   (CTRL_MODES | 0x03u | (1u << 5))       /* レイヤ 0 と 1、1 はインデックス 0 が透明 */
#define CTRL_2D_ONLY (CTRL_MODES | 0x02u)                   /* レイヤ 1 だけ、不透明 */

/* DMA (0x0B00_0300、CPU ごと)。SRC / DST の上位 8bit が 0x01 なら CPU 専用メモリ */
#define DMA_DST     (*(vu32 *)0x0B000300u)
#define DMA_SIZE    (*(vu32 *)0x0B000304u)  /* [15:0] 幅 (16bit 画素) [31:16] 高さ */
#define DMA_STRIDE  (*(vu32 *)0x0B000308u)
#define DMA_FILL    (*(vu32 *)0x0B00030Cu)
#define DMA_CTRL    (*(vu32 *)0x0B000314u)  /* [0] commit [2:1] モード (0 = 塗り、2 = ワードコピー) */
#define DMA_STATUS  (*(vu32 *)0x0B000318u)  /* [0] busy */
#define DMA_SRC     (*(vu32 *)0x0B000320u)
#define DMA_SSTRIDE (*(vu32 *)0x0B000324u)
#define DMA_KEYCOL  (*(vu32 *)0x0B000328u)  /* [16] 色キーを使う */

/* DDR3 の画面 3 枚ずつ。レイヤの BASE は 128bit 語の番号なので 16 バイト境界に置く。帯は 0 のまま */
#define NFB 3
static uint8_t fb3d[NFB][FB_W * FB_H] __attribute__((aligned(16)));   /* レイヤ 0 */
static uint8_t fb2d[NFB][FB_W * FB_H] __attribute__((aligned(16)));   /* レイヤ 1 */
static uint8_t work2d[HB_W * HB_H] __attribute__((aligned(16)));    /* 2D の作業用 (I_VideoBuffer、表示しない) */
static uint8_t fbmask[FB_W * FB_H] __attribute__((aligned(16)));   /* レイヤ 2、帯のマスク */
static int back;                  /* 次に DMA で書く方 (表示中でも予約中でもない) */

unsigned char *DG_VideoBuffer(void) { return work2d; }
unsigned char *hb_3d_base(void) { return fb3d[back] + BAND * FB_W; }

/* ---- 帰線の割り込みで表示を切り替える / 縦 1.2 倍 (hobicom-doom と同じ) ----
 * BASE と CTRL はラインごとのフェッチ開始で効く (帰線を待たない) ので、帰線の割り込み (ベクタ 0x40) の中で書く。
 * DG_DrawFrame は予約を置くだけ。予約が切り替わる前に次が来たら、古い方は出さない。
 * 縦 1.2 倍: 200 行を 240 行に。ライン 6k+2 (k = 0..39) のラスタ割り込み (ベクタ 0x43) で SCRY を 1 戻し、
 * 5 行ごとに 1 行を 2 回出す。帰線で SCRY = BAND に戻す。SCRY は VHEIGHT (240) で折り返す */
static int stretch FAST;
static volatile int rk FAST;
static volatile int shown FAST;
static volatile int flip_idx FAST = -1;
static volatile uint32_t flip_ctrl FAST;   /* 切り替えるときの CTRL */
static uint32_t vectab[256] __attribute__((aligned(1024), section(".fast.vectab")));   /* 割り込みの表 */

#pragma GCC optimize ("no-delayed-branch")
void __attribute__((interrupt_handler)) FASTCODE vbl_isr(void)
{
    int i;
    IRQ_PEND = 0x01u;
    i = flip_idx;
    if (i >= 0) {
        GLYR[0 * 8 + 0] = ((uint32_t)fb3d[i] - 0x20000000u) / 16u;
        GLYR[1 * 8 + 0] = ((uint32_t)fb2d[i] - 0x20000000u) / 16u;
        GCOM[0] = flip_ctrl;
        shown = i;
        flip_idx = -1;
    }
    if (stretch) {
        GLYR[0 * 8 + 4] = BAND;
        GLYR[1 * 8 + 4] = BAND;
        rk = 0;
        LINECMP = 2u;
    }
}
void __attribute__((interrupt_handler)) FASTCODE raster_isr(void)
{
    uint32_t k, y;
    IRQ_PEND = 0x10u;
    k = (uint32_t)++rk;           /* ライン 6(k-1)+2 */
    y = BAND + FB_H - k;          /* SCRY = BAND - k を 240 で折り返す */
    if (y >= FB_H) y -= FB_H;
    GLYR[0 * 8 + 4] = y;
    GLYR[1 * 8 + 4] = y;
    y = 6u * k + 2u;
    LINECMP = y < FB_H ? y : FB_H;    /* 240 = 一致しない (このフレームはおしまい) */
}
/* 1ms: 時計を共有メモリへ写す (hb.h の HB_CLOCK。CPU1 以降が帯を描き終えた時刻に使う) / 効果音を混ぜる (sound.c) /
 * 音楽を進める (music.c) */
void hb_sound_tick(void);
void hb_sound_report(void);
void hb_music_tick(void);
void __attribute__((interrupt_handler)) FASTCODE tick_isr(void)
{
    uint32_t t = TMR_US;
    IRQ_PEND = 0x02u;
    HB_CLOCK = t;
    hb_sound_tick();
    hb_music_tick();
    hb_stat.isr += TMR_US - t;
}
void __attribute__((interrupt_handler)) FASTCODE stub_isr(void) { }
#pragma GCC reset_options

static inline uint32_t irq_mask(void)
{
    uint32_t sr, n;
    __asm__ volatile ("stc sr, %0" : "=r"(sr));
    n = sr | 0xF0u;
    __asm__ volatile ("ldc %0, sr" : : "r"(n));
    return sr;
}
static inline void irq_restore(uint32_t sr) { __asm__ volatile ("ldc %0, sr" : : "r"(sr)); }

/* 0x00-0x3F は起動したときの VBR (ROM) の表から写す。0x40 から先は空のハンドラ、使うものだけ自前 */
static uint32_t vbr0;
static void irq_init(void)
{
    const volatile uint32_t *cur;
    uint32_t i, sr;
    __asm__ volatile ("stc vbr, %0" : "=r"(vbr0));
    cur = (const volatile uint32_t *)vbr0;
    for (i = 0; i < 0x40u; i++) vectab[i] = cur[i];
    for (i = 0x40u; i < 256u; i++) vectab[i] = (uint32_t)&stub_isr;
    vectab[0x40] = (uint32_t)&vbl_isr;
    vectab[0x41] = (uint32_t)&tick_isr;
    vectab[0x43] = (uint32_t)&raster_isr;
    __asm__ volatile ("ldc %0, vbr" : : "r"(vectab));
    HB_CLOCK = TMR_US;
    hb_clock_on = 1;
    IRQ_PEND = 0x13u;
    IRQ_ENABLE |= stretch ? 0x13u : 0x03u;                  /* vblank と 1ms (とラスタ) を足す */
    __asm__ volatile ("stc sr, %0" : "=r"(sr));
    irq_restore(sr & ~0xF0u);                               /* IMASK = 0 */
}

/* 終わるとき: 割り込みを止め、VBR を起動したときの物に戻す (ROM の表には 0x40 から先が無い) */
static void irq_stop(void)
{
    irq_mask();
    IRQ_ENABLE &= ~0x13u;
    IRQ_PEND = 0x13u;
    LINECMP = FB_H;
    __asm__ volatile ("ldc %0, vbr" : : "r"(vbr0));
}

/* 2D の 3D の範囲を 0 に (DMA の塗り)。3D は CPU 専用メモリに描くので、その間に DMA が DDR3 を塗れる */
void hb_clear2d_view_start(void)
{
    DMA_DST    = (uint32_t)(work2d + viewwindowy * HB_W + viewwindowx);
    DMA_SIZE   = ((uint32_t)viewheight << 16) | ((uint32_t)scaledviewwidth / 2u);
    DMA_STRIDE = HB_W;
    DMA_FILL   = 0;
    DMA_CTRL   = 1u;
}
void hb_clear2d_view_wait(void) { while (DMA_STATUS & 1u) { } }

/* 終わるとき (timedemo の結果、I_Error など) はレイヤを消して、テキスト面 (stdout / stderr の出先) だけを
 * 黒地で見せる。実機は UART を読む手段が無いので、結果はテキスト面で読む */
static uint32_t frames_drawn, first_frame_ms, first_frame_us;
/* 1 回描くまでにゲームが進んだティックの数ごとのフレーム数 (2 枚目から)。0 = 同じ場面の描き直し、1 = 毎ティック
 * 描けた、2 以上 = コマ落ち */
static uint32_t tpf[4];
static int tpf_last;

/* 1 フレームあたりの ms (小数 1 桁) */
static void put_ms(const char *name, uint32_t us, uint32_t n)
{
    uint32_t per = n ? (uint32_t)(((uint64_t)us + n / 20u) * 10u / n / 1000u) : 0;   /* 0.1 ms */
    printf(" %s %lu.%lu", name, (unsigned long)(per / 10u), (unsigned long)(per % 10u));
}

static void show_text_only(void)
{
    uint32_t n = frames_drawn > 1 ? frames_drawn - 1 : 0;   /* 測ったのは 2 枚目からのフレーム */
    uint32_t all = TMR_US - first_frame_us;
    uint32_t known = hb_stat.render + hb_stat.wait3d + hb_stat.draw + hb_stat.idle;
    irq_stop();
    GCOM[0] = 0;
    printf("hb: %d tics, %lu frames in %lu ms\n", gametic, (unsigned long)frames_drawn,
           (unsigned long)(iocs_gettick() - first_frame_ms));
    /* 1 フレームの内訳 (CPU0)。other = ゲームを進める・2D を描くなど */
    printf("hb ms/frame:");
    put_ms("all", all, n);
    put_ms("3d", hb_stat.render, n);
    put_ms("wait3d", hb_stat.wait3d, n);
    put_ms("draw", hb_stat.draw, n);
    put_ms("idle", hb_stat.idle, n);
    put_ms("other", all > known ? all - known : 0, n);
    put_ms("(isr", hb_stat.isr, n);   /* 1ms の割り込み。上のどれかの中に入っている */
    printf(")\n");
    printf("hb tics/frame: 0 %lu / 1 %lu / 2 %lu / 3+ %lu\n", (unsigned long)tpf[0],
           (unsigned long)tpf[1], (unsigned long)tpf[2], (unsigned long)tpf[3]);
    hb_smp_report(n);
    hb_sound_report();
}

static void layer_init(int n, uint8_t *buf)
{
    GLYR[n * 8 + 0] = ((uint32_t)buf - 0x20000000u) / 16u;   /* BASE (128bit 語) */
    GLYR[n * 8 + 1] = FB_W / 16u;                             /* STRIDE: 8bpp は 1 語 16 画素 → 20 */
    GLYR[n * 8 + 2] = FB_H;                                   /* VHEIGHT */
    GLYR[n * 8 + 3] = 0;                                      /* SCRX */
    GLYR[n * 8 + 4] = 0;                                      /* SCRY */
}

void DG_Init(void)
{
    atexit(show_text_only);
    memset(fb3d, 0, sizeof(fb3d));
    memset(fb2d, 0, sizeof(fb2d));
    memset(work2d, 0, sizeof(work2d));
    memset(fbmask, 0, sizeof(fbmask));
    memset(fbmask, 1, BAND * FB_W);                                 /* 上の帯 */
    memset(fbmask + (BAND + SCR_H) * FB_W, 1, BAND * FB_W);         /* 下の帯 */
    PAL8[2 * 256 + 1] = 0x0000u;                                    /* レイヤ 2 の 1 番 = 黒 */
    layer_init(0, fb3d[0]);
    layer_init(1, fb2d[0]);
    layer_init(2, fbmask);
    stretch = !M_CheckParm("-hbnostretch");
    if (stretch) {                /* 帰線の割り込みが来るまでの最初のフレームも、画像の先頭から */
        GLYR[0 * 8 + 4] = BAND;
        GLYR[1 * 8 + 4] = BAND;
    }
    back = 1;
    shown = 0;
    GCOM[1] = 0x0000u;                                              /* BACKDROP 黒 */
    GCOM[0] = stretch ? CTRL_2D_ONLY : (CTRL_2D_ONLY | CTRL_MASK);
    irq_init();
}

static int text_cleared;

void DG_DrawFrame(void)
{
    int with3d = hb_rendered;
    uint32_t ctrl, sr;
    uint32_t t = TMR_US, w0 = hb_stat.wait3d;
    int i;

    if (!frames_drawn++) {        /* 内訳はここから数える (最初の絵を出すまでの読み込みなどを入れない) */
        first_frame_ms = iocs_gettick();
        first_frame_us = t;
        memset(&hb_stat, 0, sizeof(hb_stat));
        hb_smp_stat_reset();
    } else {
        int d = gametic - tpf_last;
        tpf[d < 3 ? d : 3]++;
    }
    tpf_last = gametic;
    if (!text_cleared) {          /* 起動のログはテキスト面 (画面の一番手前) に出ているので、絵が出たら消す */
        iocs_cls();
        text_cleared = 1;
    }
    if (palette_changed) {
        for (i = 0; i < 256; i++) {
            /* struct color はビットフィールドなので名前で読む (ビッグエンディアンでは並びが逆) */
            uint32_t r = colors[i].r, g = colors[i].g, b = colors[i].b;
            uint32_t c = ((r >> 3) << 11) | ((g >> 2) << 5) | (b >> 3);
            PAL8[i] = c;                          /* レイヤ 0 */
            PAL8[256 + i] = c;                    /* レイヤ 1 */
        }
        palette_changed = false;
    }
    if (with3d && !hb_3d_done) {   /* 複数 CPU で描いたフレームは、各 CPU がもう送ってある (smp.c) */
        /* CPU 専用メモリの 3D の範囲を、裏の画面の同じ場所へ (ワードコピー、色キーなし)。待つのは下で 2D と
         * まとめて: 次のフレームを CPU 専用メモリに描き始める前に読み終わっていること */
        uint32_t off = (uint32_t)viewwindowy * FB_W + (uint32_t)viewwindowx;
        DMA_DST     = (uint32_t)(fb3d[back] + BAND * FB_W + off);
        DMA_SIZE    = ((uint32_t)viewheight << 16) | ((uint32_t)scaledviewwidth / 2u);
        DMA_STRIDE  = FB_W;
        DMA_SRC     = (uint32_t)(HB_VBUF3D + off);
        DMA_SSTRIDE = HB_W;
        DMA_KEYCOL  = 0;
        DMA_CTRL    = (2u << 1) | 1u;
    }
    /* 2D の作業用バッファを、レイヤ 1 の裏の画面の帯の間へ (DDR3 どうしの DMA)。3D の DMA と続けて積み、
     * まとめて待つ。次のフレームで Heretic が作業用バッファに描き始める前に読み終わっていること */
    DMA_DST     = (uint32_t)(fb2d[back] + BAND * FB_W);
    DMA_SIZE    = ((uint32_t)HB_H << 16) | (HB_W / 2u);
    DMA_STRIDE  = FB_W;
    DMA_SRC     = (uint32_t)work2d;
    DMA_SSTRIDE = HB_W;
    DMA_KEYCOL  = 0;
    DMA_CTRL    = (2u << 1) | 1u;
    while (DMA_STATUS & 1u) { }
    hb_smp_wait();                /* 複数 CPU: ほかの CPU が帯を送り終わるのを待つ (CPU0 はその間に 2D を描いた) */
    ctrl = with3d ? CTRL_3D_2D : CTRL_2D_ONLY;
    if (!stretch)
        ctrl |= CTRL_MASK;        /* 等倍のときは上下の帯をレイヤ 2 で塞ぐ */
    /* 帰線の割り込みに切り替えを予約して、次に描く画面を選ぶ (表示中でも予約中でもない方) */
    sr = irq_mask();
    flip_ctrl = ctrl;
    flip_idx = back;
    for (i = 0; i < NFB && (i == shown || i == back); i++) { }
    back = i;
    irq_restore(sr);
    hb_rendered = hb_3d_done = 0;
    if (frames_drawn > 1)
        hb_stat.draw += TMR_US - t - (hb_stat.wait3d - w0);
}

void DG_SleepMs(uint32_t ms)
{
    uint32_t t0 = iocs_gettick(), t = TMR_US;
    while (iocs_gettick() - t0 < ms) { }
    hb_stat.idle += TMR_US - t;
}

uint32_t DG_GetTicksMs(void) { return iocs_gettick(); }

/* ---- キー: KBD の make/break FIFO と FC パッドを、押した / 離したのキューに (hobicom-doom と同じ) ----
 * IOCS_GETKEY (押されているキーの一覧) を読むだけだと、画面の切り替えの間などに押して離したキーが消える。
 * KBD (0x0200_00C0) はハードで make/break を 32 個まで貯める。修飾キーは FIFO に入らないので STATUS の差分 */
#define KBD_DATA    (*(vu32 *)0x020000C0u)  /* pop: [7]=make [6:0]=キーコード (HID 0x04..0x67) */
#define KBD_STATUS  (*(vu32 *)0x020000C4u)  /* [0]=FIFO 非空 [1]=overflow [15:8]=生 modifier */
#define KBD_CONTROL (*(vu32 *)0x020000C8u)  /* [1]=overflow クリア */
#define KQ 32
static struct { uint8_t pressed, key; } kq[KQ];
static unsigned int kq_head, kq_tail;

static void kq_push(int pressed, unsigned char key)
{
    unsigned int n = (kq_tail + 1u) % KQ;
    if (!key || n == kq_head) return;
    kq[kq_tail].pressed = (uint8_t)pressed;
    kq[kq_tail].key = key;
    kq_tail = n;
}

/* USB HID の使用番号 → doomkeys.h のキー。0 は使わない。
 * Heretic で使う分を DOOM より足した: [ ] (道具を選ぶ)、PgUp / PgDn / Del (上下を見る・正面)、
 * Home / End / Ins (飛ぶ)、記号 */
static unsigned char hid_to_key(uint8_t u)
{
    if (u >= 0x04 && u <= 0x1D) return (unsigned char)('a' + (u - 0x04));
    if (u >= 0x1E && u <= 0x26) return (unsigned char)('1' + (u - 0x1E));
    if (u >= 0x3A && u <= 0x43) return (unsigned char)(KEY_F1 + (u - 0x3A));
    switch (u) {
    case 0x27: return '0';
    case 0x28: return KEY_ENTER;
    case 0x29: return KEY_ESCAPE;
    case 0x2A: return KEY_BACKSPACE;
    case 0x2B: return KEY_TAB;
    case 0x2C: return KEY_USE;             /* スペース = 使う (m_controls.c の key_use) */
    case 0x2D: return KEY_MINUS;
    case 0x2E: return KEY_EQUALS;
    case 0x2F: return '[';
    case 0x30: return ']';
    case 0x31: return '\\';
    case 0x33: return ';';
    case 0x34: return '\'';
    case 0x35: return '`';
    case 0x36: return ',';
    case 0x37: return '.';
    case 0x38: return '/';
    case 0x44: return KEY_F11;
    case 0x45: return KEY_F12;
    case 0x48: return KEY_PAUSE;
    case 0x49: return KEY_INS;
    case 0x4A: return KEY_HOME;
    case 0x4B: return KEY_PGUP;
    case 0x4C: return KEY_DEL;
    case 0x4D: return KEY_END;
    case 0x4E: return KEY_PGDN;
    case 0x4F: return KEY_RIGHTARROW;
    case 0x50: return KEY_LEFTARROW;
    case 0x51: return KEY_DOWNARROW;
    case 0x52: return KEY_UPARROW;
    }
    return 0;
}

/* 修飾キー: bit0 L-Ctrl / bit1 L-Shift / bit2 L-Alt / bit4 R-Ctrl / bit5 R-Shift / bit6 R-Alt */
static unsigned char mod_to_key(int bit)
{
    switch (bit & 3) {
    case 0:  return KEY_FIRE;              /* Ctrl = 撃つ (key_fire) */
    case 1:  return KEY_RSHIFT;            /* Shift = 走る (key_speed) */
    case 2:  return KEY_RALT;              /* Alt = 横歩き (key_strafe) */
    default: return 0;
    }
}

/* FC パッド: [7]A [6]B [5]SELECT [4]START [3]U [2]D [1]L [0]R */
static const unsigned char pad_key[8] = {
    KEY_RIGHTARROW, KEY_LEFTARROW, KEY_DOWNARROW, KEY_UPARROW,
    KEY_ENTER, KEY_ESCAPE, KEY_USE, KEY_FIRE
};

static void poll_input(void)
{
    static uint32_t prev_mod, prev_pad;
    uint32_t st, mod, pad;
    int i;

    st = KBD_STATUS;
    while (st & 1u) {
        uint32_t v = KBD_DATA;
        kq_push((v >> 7) & 1u, hid_to_key((uint8_t)(v & 0x7Fu)));
        st = KBD_STATUS;
    }
    if (st & 2u) KBD_CONTROL = 2u;
    mod = (st >> 8) & 0xFFu;
    for (i = 0; i < 8; i++) {
        if (i == 3 || i == 7) continue;                /* GUI は使わない */
        if (((mod ^ prev_mod) >> i) & 1u) kq_push((mod >> i) & 1u, mod_to_key(i));
    }
    prev_mod = mod;

    pad = iocs_getpad() & 0xFFu;
    for (i = 0; i < 8; i++)
        if (((pad ^ prev_pad) >> i) & 1u) kq_push((pad >> i) & 1u, pad_key[i]);
    prev_pad = pad;
}

int DG_GetKey(int *pressed, unsigned char *key)
{
    if (kq_head == kq_tail) poll_input();
    if (kq_head == kq_tail) return 0;
    *pressed = kq[kq_head].pressed;
    *key = kq[kq_head].key;
    kq_head = (kq_head + 1u) % KQ;
    return 1;
}

static const char *const default_args[] = { "heretic", "-iwad", "/HERETIC1.WAD" };

#endif /* HEADLESS */

void DG_SetWindowTitle(const char *title) { (void)title; }

/* ---- スタックを共有メモリへ (hobicom-doom と同じ) ----
 * crt0 のスタックは DDR3 で、書き込みがキャッシュを素通しする。共有メモリ (0x0203_0000、64KB) は CPU 1 個なら
 * 待ちなしでキャッシュを通らない。上の端 16KB (0x0203_C000-0x0203_FFFF) を使う */
#define STACK_TOP 0x02040000u
void call_on_stack(void (*fn)(void), uint32_t sp);
__asm__ (
    "    .text\n    .align 2\n    .global _call_on_stack\n_call_on_stack:\n"
    "    mov     r15, r0\n    mov     r5, r15\n    mov.l   r0, @-r15\n    sts.l   pr, @-r15\n"
    "    jsr     @r4\n    nop\n    lds.l   @r15+, pr\n    mov.l   @r15+, r0\n    rts\n    mov     r0, r15\n");

static void heretic_main(void) __attribute__((noreturn));
void fastmem_init(void);

int main(void)
{
    __asm__ volatile ("stc sr,r0\n\tor #0xf0,r0\n\tldc r0,sr" : : : "r0");   /* 割り込みは DG_Init まで止める */
    call_on_stack(heretic_main, STACK_TOP);
    return 0;
}

static void heretic_main(void)
{
    static char *argv[32];
    static char argbuf[512];
    int argc = 0, n;
    unsigned int i;

    fastmem_init();               /* 割り込みと音のプログラムを共有メモリへ (fastmem.c)。割り込みを入れる前に */
    iocs_cls();
    n = iocs_fs_stat("/HERETIC.ARG");
    if (n > 0) {
        char *p = argbuf;
        if (n > (int)sizeof(argbuf) - 1) n = sizeof(argbuf) - 1;
        n = iocs_fs_read("/HERETIC.ARG", 0, n, argbuf);
        argbuf[n < 0 ? 0 : n] = 0;
        argv[argc++] = "heretic";
        while (*p && argc < (int)(sizeof(argv) / sizeof(argv[0])) - 1) {
            while (*p == ' ' || *p == '\t' || *p == '\r' || *p == '\n') *p++ = 0;
            if (!*p) break;
            argv[argc++] = p;
            while (*p && *p != ' ' && *p != '\t' && *p != '\r' && *p != '\n') p++;
        }
    } else {
        for (i = 0; i < sizeof(default_args) / sizeof(default_args[0]); i++)
            argv[argc++] = (char *)default_args[i];
    }
    argv[argc] = 0;

    doomgeneric_Create(argc, argv);
    for (;;) doomgeneric_Tick();
}
