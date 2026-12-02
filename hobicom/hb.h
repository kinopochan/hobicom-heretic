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

#endif
