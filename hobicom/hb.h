/* hb.h -- ほびこん側の部品どうしの取り決め (hobicom_main.c / layers.c)。doom-hobicom の hobicom/hb.h から写した */
#ifndef HOBICOM_HB_H
#define HOBICOM_HB_H

#include <stdint.h>

/* 3D を描くバッファ: CPU 専用メモリ (0x0100_0000、待ちなし) の 320x200 (画面と同じ並び、3D の範囲だけ使う)。
 * 2D (ステータスバー・メッセージ・メニュー・タイトル・枠など) は I_VideoBuffer (DG_VideoBuffer が返す、DDR3) */
#define HB_VBUF3D ((unsigned char *)0x01000000u)
#define HB_W 320
#define HB_H 200

/* 1 フレームの間の印 (layers.c が立て、DG_DrawFrame が見て消す) */
extern int hb_rendered;           /* このフレームで 3D を描いた (R_RenderPlayerView) */

/* 2D のバッファの 3D の範囲を 0 (= レイヤ 1 の透明) にする。3D を描く前に始めて、2D を描く前に終わっていること。
 * 普通の版は DMA の塗り (hb_clear2d_view_start で積み、hb_clear2d_view_wait で待つ)、表示なしは memset */
void hb_clear2d_view_start(void);
void hb_clear2d_view_wait(void);

/* 3D と 2D を 1 枚に合成する (ハードのレイヤの合成と同じ規則: 3D の範囲で 2D が 0 なら 3D)。
 * with3d = 0 なら 2D をそのまま。表示なし版のハッシュに使う */
void hb_composite(unsigned char *dst, int with3d);

/* 複数 CPU で 3D を描く (smp.c)。hb_3d_base はバックエンドが返す「このフレームの 3D の画面」(DDR3、行の間隔 320、
 * 画面の左上が先頭)。複数 CPU で描いたフレームは hb_3d_done が立ち、DG_DrawFrame は 3D を送らない。
 * hb_3d_src は合成 (表示なし版のハッシュ) に使う 3D の絵 (同じ並び)。
 * hb_smp_render は CPU0 の帯を描いたら戻る。ほかの CPU が終わるのは hb_smp_wait で待つ (2 回目からは何もしない) */
struct player_s;
unsigned char *hb_3d_base(void);
extern int hb_3d_done;
extern unsigned char *hb_3d_src;
int hb_smp_n(void);
void hb_smp_render(struct player_s *p, unsigned char *dst);
void hb_smp_wait(void);
uint32_t hb_smp_miss(void);

/* CPU0 の µs の時計 (TMR_US) の写し。共有メモリ (smp.c の連絡欄の最後の語) に、1ms の割り込み (CPU0) が書く。
 * CPU1 以降はタイマーが見えないので、帯を描き終えた時刻をこれで残す (smp.c の帯の幅の調整)。
 * hb_clock_on = 割り込みが書いている (表示なし版は書かないので 0、帯の幅は等分のまま) */
#define HB_CLOCK (*(volatile uint32_t *)0x02039BFCu)
extern int hb_clock_on;

/* 終わるときに出す 1 フレームの内訳 (CPU0 の µs の合計。最初のフレームを出したところから数える)。
 * 足して残りが「その他」(ゲームを進める・2D を描く・音など) */
struct hb_stat {
    uint32_t render;              /* 3D を描く (layers.c の R_RenderPlayerView。複数 CPU なら CPU0 の帯だけ) */
    uint32_t wait3d;              /* 複数 CPU: ほかの CPU が帯を送り終わるのを待った時間 (hb_smp_wait) */
    uint32_t draw;                /* DG_DrawFrame (パレット・DMA。wait3d は入れない) */
    uint32_t idle;                /* DG_SleepMs (次のティックの時刻が来るまで) */
    uint32_t isr;                 /* 1ms の割り込み (効果音を混ぜる・曲を進める)。上のどれかの中に入っている */
};
extern struct hb_stat hb_stat;
void hb_smp_stat_reset(void);
void hb_smp_report(uint32_t frames);

#endif
