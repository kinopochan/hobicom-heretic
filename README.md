# heretic-hobicom

Raven Software の **Heretic**（1994）を、ほびこん（SH-2）で動かす移植。エンジンは
[Chocolate Doom](https://github.com/chocolate-doom/chocolate-doom) 2.1.0 の Heretic（GPL v2）。
画面・入力などのつなぎは、同じほびこん向けの DOOM の移植（doom-hobicom）から写した。

**いまの状態（2026-12-02）: 段階 1。CPU 1 個で、シェアウェア版（第 1 話）のタイトル・デモ再生・
メニュー・新しいゲーム・セーブ・ロードが実機でも動く。timedemo は約 8.6 fps（1 CPU）。** 3D と 2D は別のレイヤに分けた（複数 CPU で描く準備）。
音・複数 CPU で描くのはまだ。

## 組み方

```sh
make                # build/HERETIC.SYS  画面とキー入力あり
make sd             # build/heretic.img  (HOBICOM.SYS = HERETIC.SYS、HERETIC1.WAD)
make headless       # build/HTICHL.SYS   表示なし。-timedemo のフレーム数とハッシュを UART に出す
make sd-headless    # build/htichl.img
make sd-timedemo    # build/htictd.img   heretic.img + HERETIC.ARG (-timedemo demo1、実機の速さを測る)
```

- コンパイラは `sh-elf-gcc -m2 -mb`、C ライブラリは sh-elf-gcc に付いている newlib (m2)
- SDK はほびこんの SDK（公開版 [kinopochan/hobicom-sdk](https://github.com/kinopochan/hobicom-sdk)、`SDK=` で場所を変えられる）:
  `iocs.h` / `hwmap.h` / `crt0_ddr3.S` / `fpu_hw.S` / `div_hw.S`
- SD イメージは QEMU の `tools/mksd.sh`（`MKSD=` で変えられる）
- **ゲームのデータは入っていない。** `wad/HERETIC1.WAD` に置く（git には入れない）。`WAD=` で製品版の `HERETIC.WAD` も使える
  （そのときは `HERETIC.ARG` で `-iwad /HERETIC.WAD`）

### シェアウェア版のデータ

id Software の FTP にあった `htic_v12.zip`（Heretic v1.2 シェアウェア、idgames の `idstuff/heretic/`。
MD5 `420b23b3d8f2cbd164c121369eaa2b09`）の中の `HTIC_V12.1` と `HTIC_V12.2` をつなげると PKZIP の自己展開形式になっていて、
`unzip` で開ける。`HERETIC1.WAD` は 5,120,920 バイト、MD5 `ae779722390ec32fa37b0d361f7d82f8`。

```sh
unzip htic_v12.zip HTIC_V12.1 HTIC_V12.2
cat HTIC_V12.1 HTIC_V12.2 > htic.exe
unzip htic.exe HERETIC1.WAD
```

配ってよい条件は同梱の `LICENSE.DOC`: 無料で、電子的な手段で、**圧縮した形のまま**なら配ってよい（売る・お金を取るのは不可）。
WAD だけを抜き出して配るのは条件から外れるので、このリポジトリでは `htic_v12.zip` の入手先を案内するだけにする。

### 動かす

実機は SD のルートに `HOBICOM.SYS`（= `HERETIC.SYS`）と `HERETIC1.WAD` を置く。
引数を変えたいときは SD のルートに `HERETIC.ARG`（引数を空白か改行で並べたテキスト）を置く（例: `-iwad /HERETIC1.WAD -warp 1 2`）。

QEMU:

```sh
qemu-system-sh4eb -M hobicom -bios sdboot.bin \
  -drive if=sd,format=raw,file=build/heretic.img -serial stdio -display sdl
```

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
| FC パッド | 十字 = 矢印、A = 撃つ、B = 使う、START = Enter、SELECT = Esc |

## ほびこん向けに変えたこと

### ソースの組み合わせ方

- `src/heretic/`: Chocolate Doom 2.1.0（`d61a8018`）の `src/heretic/` そのまま。DOS 版の名残で組まれていなかった `i_ibm.c` /
  `i_sound.c` / `i_sound.h` は外した。DeHackEd（`deh_*.c`）は組まない（`FEATURE_DEHACKED` を切っている）
- `src/*.c`（共通部分）: doom-hobicom（`ec9dc1b`）の `doomgeneric/` から、Chocolate Doom の共通部分に当たる物だけを写した
  （doomgeneric は Chocolate Doom 2.1.0 にいちばん近い。`i_video.c` / `i_sound.c` などの SDL の部分を doomgeneric の物に
  置き換えてある。ほかの共通のファイルはほぼ同じ）。DOOM の物（`src/doom/` に当たる物）は写していない
- Heretic 版の doomgeneric のような既存の物は見つからなかった（2026-12-02）ので、上の 2 つを自分で組み合わせた

### Heretic 側の変更（`HOBICOM`）

- `src/heretic/d_main.c`: `D_DoomLoop` の無限ループの中身を `doomgeneric_Tick` に出し、`D_DoomLoop` は 1 回進めて戻る
  （doomgeneric の DOOM と同じ形。ループはバックエンドの `main` が回す）。`D_DoomMain` の `D_DoomLoop(); // Never returns` の
  あとに `return`
- 起動画面（DOS の 80x25 の文字画面、Chocolate Doom は SDL の textscreen）は使わない。`hobicom/compat/txt_main.h` /
  `txt_io.h` が `TXT_Init` で 0 を返す代わり。起動のログはテキスト面に出る
- `-fcommon`: Heretic は `.h` で宣言だけの変数（`gametic` など）が共通部分の定義と重なる前提（昔の gcc の既定）
- `hobicom/compat.c`: `DEH_Checksum`（DeHackEd を組まないので 0）

- **ビッグエンディアンの直し**: パッチ（絵）の幅 `patch->width` を `SHORT()` を通さずに読んでいた所（`sb_bar.c` 3 か所、
  `in_lude.c` 6 か所、`f_finale.c` 2 か所、`ct_chat.c` 3 か所）。WAD はリトルエンディアンなので SH-2 では幅が大きな数になり、
  **全画面表示（体力の数字）で `Bad V_DrawShadowedPatch` で止まった**。レベルの終わりの集計画面・終わりの文章・チャットも同じ。
  `ct_chat.c` 以外は上流でも 2.1.0 のあとに直されている（`4e5e16c1` / `66205bbf` / `e7abef98`）

### 共通部分の変更

- `src/i_video.c`: `I_InitGraphics` の終わりで `V_RestoreBuffer()` と `I_SetPalette(PLAYPAL)` を呼ぶ。どちらも Chocolate Doom が
  ここでやっていたことで、doomgeneric は DOOM の `D_DoomLoop` / `D_Display` 側に移していた。Heretic はやらないので、
  **2D（タイトル・ステータスバー・メニュー）が NULL（0 番地）に描かれて出なかった、タイトルが真っ黒だった**
- `src/i_video.c`: 使っていない DOOM の `d_main.h` を外した
- doom-hobicom で入れた変更（`HOBICOM`）はそのまま: 描くバッファはバックエンドが決める、`d_loop.c` の「同じ場面を描き直さない」、
  `m_config.c` のセーブのディレクトリ（`SAVEGAME`）、`i_system.c` のゾーン 64MB

### バックエンド `hobicom/hobicom_main.c`

doom-hobicom の `hobicom/doomgeneric_hobicom.c` から写して簡単にした（まだ複数 CPU で描かない）。

- 画面: レイヤ 0 = 3D、レイヤ 1 = 2D（ステータスバー・メッセージ・メニュー・タイトル・自動地図・画面の枠。インデックス 0 が透明）、
  どちらも 8bpp で同じパレット。3D は CPU 専用メモリ（`0x0100_0000`、待ちなし）の 320×200 に、2D は表示しない作業用のバッファ
  （DDR3、`I_VideoBuffer`）に描く。1 フレームごとに DMA で DDR3 の裏の画面（320×240 の上下 20 行の帯の間）へ送り、
  帰線の割り込み（ベクタ 0x40）でレイヤ 0 / 1 の BASE を切り替える（3 枚ずつ）。3D を描かないフレーム（タイトル・
  自動地図・集計画面）はレイヤ 1 だけを不透明で出す
- **3D と 2D を分ける** `hobicom/layers.c`（doom-hobicom の物から写した。`--wrap` で包む）: `R_InitBuffer` で 3D の描き先を
  CPU 専用メモリへ。`R_RenderPlayerView` の前に 2D の 3D の範囲を DMA で 0（透明）に塗り始める（Heretic は「3D が上書きする」
  ことでメッセージやメニューを消しているので）。**DOOM と違うところ**: Heretic は画面を小さくしたときの枠
  （`R_DrawViewBorder` / `R_DrawTopBorder`）を `R_RenderPlayerView` の中で 2D に描き、3D の範囲まで床の模様で塗る
  （3D があとで上書きする前提）。この 2 つも包み、塗り終わるのを待ってから描き、描いたあと 3D の範囲を塗り直す。
  Heretic には DOOM の wipe（画面が溶ける切り替え）が無いので、その分の合成は要らない
- **縦 1.2 倍**: 原作は 320×200 を 4:3 の画面に出していたので、ラスタ割り込み（ベクタ 0x43）でライン 6k+2 ごとに SCRY を 1 戻し、
  5 行ごとに 1 行を 2 回出す。`-hbnostretch` で等倍（上下に黒い帯、レイヤ 2 のマスクで塞ぐ）
- キー: KBD（`0x0200_00C0`）の make/break FIFO。修飾キーは STATUS の差分。FC パッドも読む。DOOM より足したキー:
  `[` `]`（道具）、PgUp / PgDn / Ins / Del / Home / End（上下を見る・飛ぶ）、記号
- スタックは共有メモリの上の端 16KB（`0x0203_C000-FFFF`）
- 終わるとき（timedemo の結果、I_Error など）はレイヤを消してテキスト面だけを見せる
- `-DHEADLESS`（`make headless`）: 表示も入力も無し。毎フレーム 3D と 2D を合成した絵（ハードと同じ規則）のハッシュ（FNV-1a）を取り、終わりに UART へ
  `HEADLESS frames=N gametic=T hash=H`。時刻は呼ばれるたびに 1ms 進む偽物なので毎回同じフレーム列になる

写した物（いずれ DOOM・Wolfenstein 3D と共通の「移植の道具箱」に切り出す予定）:

| ここ | 写した元（doom-hobicom `ec9dc1b`） |
|---|---|
| `src/*.c` / `src/*.h` | `doomgeneric/` の共通部分 |
| `hobicom/hobicom_main.c` | `hobicom/doomgeneric_hobicom.c`（画面の切り替え・縦 1.2 倍・キー・スタック・引数のファイル） |
| `hobicom/layers.c` / `hobicom/hb.h` | `hobicom/layers.c` / `hobicom/hb.h`（帯に分ける部分と wipe を除いた。枠の 2 つを足した） |
| `hobicom/syscalls.c` | `hobicom/syscalls.c`（そのまま） |
| `hobicom/heretic.ld.S` | `hobicom/doom.ld.S`（`.fasttext` と `.iramK` を除いた） |

## 確かめたこと（2026-12-02、QEMU）

- 表示なし: シェアウェア版の `-timedemo demo1` が最後まで再生されて 2734 フレーム（2734 ティック）。2 回回してハッシュは同じ
  （`6dcf3c22`、この .SYS で）。ハッシュは同じ .SYS どうしでしか比べられない（doom-hobicom の README と同じ理由）
- 画面あり: タイトル（TITLE → 注意書き）、デモ再生（ステータスバーつき）、メニュー、新しいゲーム（難しさを選ぶ）、撃つ、
  セーブ（`/SAVEGAME/HTICSAV0.HSG`、「GAME SAVED」が出る）

### 3D と 2D を別のレイヤに（2026-12-02、QEMU）

- **表示なしの timedemo で、合成した絵がレイヤに分ける前と全フレーム同じ**（500 フレームごとのハッシュも最後の `6dcf3c22` も同じ）。
  ハッシュが同じ .SYS どうしでしか比べられないのは、絵の読み違い（DOOM の「既知のずれ」）があるときだけで、ここでは同じになった
- 画面あり: 普通の大きさ、小さくした画面（枠）、全画面（ステータスバーの代わりの数字）、自動地図

## 確かめたこと（2026-12-02、実機）

- 起動してデモが再生される。キーボードで操作でき、セーブとロードも動く。FC パッドはまだ試していない

| 日付 | 環境 | 結果 |
|---|---|---|
| 2026-12-02 | 実機 1 CPU（CPU 専用メモリに描いて DMA、スタックは共有メモリ、`.fasttext` なし） | `timed 2734 gametics in 10872 realtics (8.801509 fps)`、`hb: 2734 tics, 2734 frames in 310307 ms` |
| 2026-12-02 | 実機 1 CPU（dd76104、3D と 2D を別のレイヤに） | 約 8.6 fps（2D の作業用バッファの塗りと転送が 1 フレームに 1 回ずつ増えた分） |

DOOM の移植の同じ形の版（`.fasttext` なし、freedoom2 demo1）は 6.8 fps だった。デモもマップも違うので、そのまま比べられない。

## まだのこと

1. デモが一周するか、FC パッド
2. デモが原作と同じに再生されているかを確かめる（ほかの機械で同じソースを組んで、終わりのプレイヤーの位置などを比べる）
3. 実機でレイヤに分けた版を確かめる（timedemo の fps、画面の大きさを変える、全画面、自動地図）。レベルの終わりの集計画面
4. 複数 CPU で 3D を縦の帯に分けて描く（`r_*.c` を複製する形。半透明の物体・流れる床が帯で崩れないか）
5. 効果音（DOOM の `sound.c` の形）、音楽（まず OPLL、そのあと dbopl で原作の AdLib の音色に）
6. 設定ファイルの名前: 起動のログが `saving config in .heretic.cfg` と言う（設定のディレクトリ `.` と `heretic.cfg` が `/` 無しでつながる）。
   8.3 名で保存できるか確かめる
7. 起動画面（DOS の文字画面 `LOADING`）をほびこんのテキスト面に出す（あれば楽しい）
