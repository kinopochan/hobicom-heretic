# hobicom-heretic

Raven Software の **Heretic**（1994）を、ほびこん（SH-2 × 8、Kintex-7）で動かす移植。
エンジンは [Chocolate Doom](https://github.com/chocolate-doom/chocolate-doom) 2.1.0 の Heretic（GPL v2）。
画面・入力・複数 CPU で描く仕組み・音は、同じ作者のほびこん版 DOOM（[kinopochan/hobicom-doom](https://github.com/kinopochan/hobicom-doom)）から写した。

**いまの状態: シェアウェア版（第 1 話）が実機で遊べる。** 3D を CPU 8 個で縦の帯に分けて描き、効果音（PCM）と曲（OPLL）つきで
`-timedemo demo1` が 37.7 fps（ゲームは 1 秒 35 ティック。CPU 1 個だと約 8.6 fps）。原作と同じ縦横比（縦 1.2 倍）。
タイトル・デモ・メニュー・セーブ / ロード・画面の大きさの変更・全画面・自動地図を実機で確かめた。

ほびこん向けに変えたこと、確かめたこと、つまずいた所は [docs/porting-notes.md](docs/porting-notes.md)。

## 要る物

- `sh-elf-gcc`（`-m2 -mb`、newlib つき）
- ほびこんの SDK: [kinopochan/hobicom-sdk](https://github.com/kinopochan/hobicom-sdk)（`iocs.h` / `hwmap.h` / `crt0_ddr3.S` /
  `fpu_hw.S` / `div_hw.S`）
- SD イメージを作る / QEMU で動かすなら、ほびこんの QEMU（hobicom-qemu、公開予定）の `tools/mksd.sh` と `qemu-system-sh4eb`
- **Heretic のゲームのデータ（WAD）。このリポジトリには入っていない**（下の「シェアウェア版のデータ」）

既定では、このリポジトリと同じ所に `hobicom-sdk/` と `hobicom-qemu/` を置く前提。違う所にあるときは `make SDK=... MKSD=...`、
または `local.mk`（git には入れない）に `SDK := ...` / `MKSD := ...` を書く。

## 組み方

```sh
make                # build/HERETIC.SYS  ほびこんで動くプログラム
make sd             # build/heretic.img  SD イメージ (HOBICOM.SYS = HERETIC.SYS、HERETIC1.WAD)
make sd-timedemo    # build/htictd.img   heretic.img + HERETIC.ARG (-timedemo demo1、速さを測る)
make headless       # build/HTICHL.SYS   表示なし。-timedemo のフレーム数と絵のハッシュを UART に出す (QEMU で確かめる用)
make sd-headless    # build/htichl.img
```

`wad/HERETIC1.WAD` を置いてから `make sd`。製品版の `HERETIC.WAD` を使うときは `make sd WAD=...` と、SD の `HERETIC.ARG` に
`-iwad /HERETIC.WAD`。

### シェアウェア版のデータ

id Software の FTP にあった `htic_v12.zip`（Heretic v1.2 シェアウェア。idgames の `idstuff/heretic/`、
MD5 `420b23b3d8f2cbd164c121369eaa2b09`）の中の `HTIC_V12.1` と `HTIC_V12.2` をつなげると PKZIP の自己展開形式になっていて、
`unzip` で開ける。`HERETIC1.WAD` は 5,120,920 バイト、MD5 `ae779722390ec32fa37b0d361f7d82f8`。

```sh
unzip htic_v12.zip HTIC_V12.1 HTIC_V12.2
cat HTIC_V12.1 HTIC_V12.2 > htic.exe
unzip htic.exe HERETIC1.WAD
mkdir -p wad && mv HERETIC1.WAD wad/
```

配ってよい条件は同梱の `LICENSE.DOC`: 無料で、電子的な手段で、**圧縮した形のまま**なら配ってよい（売る・お金を取るのは不可）。
WAD だけを抜き出して配るのは条件から外れるので、このリポジトリと Releases には WAD を置かず、入手先を案内するだけにしている。

## 動かす

実機: SD のルートに `HOBICOM.SYS`（= `HERETIC.SYS`）と `HERETIC1.WAD` を置く（`make sd` の SD イメージを書いてもよい）。
引数を変えたいときは SD のルートに `HERETIC.ARG`（引数を空白か改行で並べたテキスト）を置く。例: `-iwad /HERETIC1.WAD -warp 1 2`

QEMU（`sdboot.bin` は SDK の `firmware/` を `./build.sh --rom` で組んだ物）:

```sh
qemu-system-sh4eb -M hobicom -smp 8 -bios sdboot.bin \
  -drive if=sd,format=raw,file=build/heretic.img -serial stdio -display sdl
```

音も出すときは `-audiodev sdl,id=snd -machine hobicom,audiodev=snd`。QEMU は動作の確かめ用で、速さは実機で測る。

### ほびこん向けの引数

| 引数 | |
|---|---|
| `-hbcpus N` | 3D を描く CPU の数（既定: いる CPU 全部） |
| `-hbnostretch` | 縦 1.2 倍にしない（上下に黒い帯） |
| `-hbnobal` | 3D の帯の幅を前のフレームの時間で決め直さず、等分のまま |
| `-nosound` / `-nomusic` / `-nosfx` | 音を止める（Chocolate Doom の物） |

`-timedemo` などが終わると、画面をテキストだけにして結果と 1 フレームの内訳（`hb ms/frame`、CPU ごとの時間、音の大きさ）を出す。
QEMU で確かめる用の引数（`-hbstrips` / `-hbstripcheck` / `-hbhashevery` / `-hbdump`）は [docs/porting-notes.md](docs/porting-notes.md)。

## 操作

| キー | Heretic |
|---|---|
| 矢印 | 前後・旋回 |
| Ctrl | 撃つ |
| スペース | 使う（ドアを開ける） |
| Shift | 走る |
| Alt | 横歩き |
| `[` / `]` / Enter | 道具を選ぶ / 使う |
| PgDn / Del / End | 上を見る / 下を見る / 正面に戻す |
| PgUp / Ins / Home | 上へ飛ぶ / 下へ飛ぶ / 高さを止める（翼を使っているとき） |
| Esc | メニュー |
| 1〜7 | 武器 |
| `-` / `=` | 画面の大きさ |
| Tab | 自動地図 |
| FC パッド | 十字 = 矢印、A = 撃つ、B = 使う、START = Enter、SELECT = Esc（実機ではまだ試していない） |

## ファイル

| 場所 | |
|---|---|
| `src/heretic/` | Chocolate Doom 2.1.0 の `src/heretic/`（ほびこん向けの変更は `#ifdef HOBICOM`） |
| `src/` | 共通部分（Chocolate Doom の共通部分を doomgeneric 経由で。ほびこん版 DOOM から写した） |
| `hobicom/` | ほびこん向けのつなぎ: 画面・入力（`hobicom_main.c`）、3D と 2D のレイヤ（`layers.c`）、複数 CPU で描く（`smp.c` / `mkcopies.sh` / `r_hbsmp.c`）、効果音（`sound.c`）、曲（`music.c`）、newlib のつなぎ（`syscalls.c`）、リンカスクリプト（`heretic.ld.S`） |
| `docs/porting-notes.md` | 移植の記録 |

## ライセンス

GNU General Public License v2（`LICENSE`）。Chocolate Doom と、Raven Software が GPL で公開した Heretic のソースに基づく。
第三者の物の出どころとライセンスは `NOTICE.md`。Heretic のゲームのデータ（WAD）は含まない（Raven Software / id Software の物）。
