/* r_strip.c -- 3D を縦の帯に分けて描くときの、いま描く帯 [hb_x0, hb_x1) (3D の範囲の列の番号)
 *
 * 描画のファイル (r_bsp.c / r_things.c の HOBICOM の所) が見る。複数 CPU で描くときは、描画のファイルと
 * 一緒に CPU ごとに複製されるので、帯も CPU ごとになる。既定は全部 (hb_x1 は viewwidth で頭打ち) */
int hb_x0 = 0;
int hb_x1 = 0x7fffffff;
