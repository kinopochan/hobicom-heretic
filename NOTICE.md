# 第三者のコード・データについて

このリポジトリが使っている、または依存している、外部の成果物の出どころとライセンスの記録です。
この移植の全体は GNU General Public License v2（`LICENSE`）。

## リポジトリに含まれるもの

### Chocolate Doom（Heretic と共通部分）
- 場所: `src/heretic/`（Chocolate Doom 2.1.0、コミット `d61a8018`、の `src/heretic/`）、`src/*.c` / `src/*.h`（共通部分）
- 出どころ: <https://github.com/chocolate-doom/chocolate-doom>
- 作者: Simon Howard ほか Chocolate Doom の貢献者。Heretic のゲームの部分は Raven Software の Heretic のソース
  （Copyright (C) 1993-1996 Id Software, Inc. / Copyright (C) 1993-2008 Raven Software、GPL v2 で公開）
- ライセンス: GNU GPL v2
- 変更は `HOBICOM` の `#ifdef` と README の「ほびこん向けに変えたこと」

### doomgeneric（共通部分のつなぎ）
- 場所: `src/` の `doomgeneric.c` / `doomgeneric.h` / `i_video.c` / `i_input.c` / `i_sound.c` / `i_system.c` / `dummy.c` など
- 出どころ: <https://github.com/ozkl/doomgeneric>（Chocolate Doom を移しやすくした物）。ほびこん向けの DOOM の移植（<https://github.com/kinopochan/hobicom-doom>）
  で変えた物を写した
- ライセンス: GNU GPL v2

### ほびこん SDK（組むときに使う。リポジトリには含まない）
- `iocs.h` / `hwmap.h` / `crt0_ddr3.S` / `fpu_hw.S` / `div_hw.S`、<https://github.com/kinopochan/hobicom-sdk>

## リポジトリに含まれないもの

### Heretic のゲームのデータ（`HERETIC1.WAD` / `HERETIC.WAD`）
- Copyright Raven Software / id Software。`wad/` に置く（`.gitignore` で除外）
- シェアウェア版（`htic_v12.zip`、Heretic v1.2 第 1 話）の `LICENSE.DOC`（2026-12-02 確認）: 無料で、電子的な手段で、
  圧縮した形のままなら配ってよい。売る・お金を取る・商用に使うのは不可。WAD だけを抜き出して配るのは条件から外れるので、
  このリポジトリは入手先の案内だけにする
- 製品版の `HERETIC.WAD` は配れない
