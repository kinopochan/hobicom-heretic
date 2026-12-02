#!/bin/sh
# mkcopies.sh -- 描画の複製を作る (hobicom-doom の hobicom/mkcopies.sh から写して Heretic に合わせた)
#
#   mkcopies.sh copy IN.o K OUT.o   IN.o (描画のファイルを ld -r でまとめた物) の中で定義している名前に hbK_ を
#                                   付けた OUT.o を作る。NetUpdate (入力や通信を触る) は何もしない hb_noop に
#   mkcopies.sh table N             複製 0..N-1 の入口の表 (render_copies.c) を標準出力へ
#
# SH の ELF は C の名前の頭に '_' が付く (C の foo は _foo) ので、_foo → _hbK_foo にする。
#
# SHARED: 描画のファイルで定義しているが、ゲームの側 (CPU0) が書き、描画の側が読む変数。複製でも元の物を見る
# ように、名前を付け替えず、複製の中の定義を弱く (weak) する (元の強い定義が使われる)。
#   skytexture   空のテクスチャ (r_plane.c で定義、g_game.c が面ごとに書く)
#   screenblocks 画面の大きさ (r_main.c で定義、メニューと設定ファイルが書く)。R_SetupFrame が毎フレーム読む
#                (上下を見るときの中心の高さ)
set -e
SHARED="_skytexture _screenblocks"
case "$1" in
copy)
    IN=$2; K=$3; OUT=$4
    MAP=$OUT.map
    sh-elf-nm -g --defined-only "$IN" | awk -v k="$K" -v sh=" $SHARED " \
        '$3 ~ /^_/ && index(sh, " " $3 " ") == 0 { print $3, "_hb" k "_" substr($3, 2) }' > "$MAP"
    echo "_NetUpdate _hb_noop" >> "$MAP"
    # 明るさの表 (r_data.c の colormaps) は、複製では r_hbsmp.c の hb_lcolormaps (その CPU の専用メモリに写した物)
    # を見る。2 つの名前を 1 回で同じ名前にはできない (objcopy が断る) ので、先に colormaps → hb_lcolormaps
    sh-elf-objcopy --redefine-sym _colormaps=_hb_lcolormaps "$IN" "$OUT.tmp"
    WEAK=""
    for s in $SHARED; do WEAK="$WEAK --weaken-symbol=$s"; done
    sh-elf-objcopy --redefine-syms="$MAP" $WEAK "$OUT.tmp" "$OUT"
    rm -f "$OUT.tmp"
    ;;
table)
    N=$2
    echo '/* 自動生成 (hobicom/mkcopies.sh table)。描画の複製 0..'$((N - 1))' の入口 */'
    echo '#include "render_copies.h"'
    k=0
    while [ $k -lt $N ]; do
        echo "void hb${k}_hb_copy_init(spritedef_t *, int, byte *, byte *, int, int);"
        echo "void hb${k}_hb_copy_setviewsize(int, int);"
        echo "void hb${k}_hb_copy_render(void *, int, int, byte *);"
        echo "extern int hb${k}_detailshift, hb${k}_viewheight;"
        k=$((k + 1))
    done
    echo 'const struct hb_copy hb_copies[HB_NCOPIES] = {'
    k=0
    while [ $k -lt $N ]; do
        echo "    { hb${k}_hb_copy_init, hb${k}_hb_copy_setviewsize, hb${k}_hb_copy_render, &hb${k}_detailshift, &hb${k}_viewheight },"
        k=$((k + 1))
    done
    echo '};'
    ;;
esac
