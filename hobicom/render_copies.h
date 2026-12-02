/* render_copies.h -- (doom-hobicom から写した) 描画の複製の入口の表 (中身は Makefile が作る build/render_copies.c、hobicom/mkcopies.sh)
 *
 * 複製 K (0..HB_NCOPIES-1) は CPU K が使う (CPU0 も、複数 CPU で描くときは複製 0 で描く)。関数は
 * hobicom/r_hbsmp.c の物 (複製の名前は hbK_hb_copy_*)。 */
#ifndef HOBICOM_RENDER_COPIES_H
#define HOBICOM_RENDER_COPIES_H

#include "doomdef.h"
#include "r_local.h"

#define HB_NCOPIES 16             /* CPU 16 個まで (hobicom_top の NCPU は 16 まで) */

struct player_s;
struct hb_copy {
    void (*init)(spritedef_t *spr, int nspr, byte *trans, byte *cmap, int blocks, int detail);
    void (*setviewsize)(int blocks, int detail);
    void (*render)(void *player, int x0, int x1, byte *buf);
    int *detailshift;
    int *viewheight;
};
extern const struct hb_copy hb_copies[HB_NCOPIES];

#endif
