# heretic-hobicom

Raven Software の **Heretic**（1994）を、ほびこん（SH-2）で動かす移植。エンジンは
[Chocolate Doom](https://github.com/chocolate-doom/chocolate-doom) 2.1.0 の Heretic（GPL v2）。
画面・入力などのつなぎは、同じほびこん向けの DOOM の移植（doom-hobicom）から写した。

**いまの状態（2026-12-02）: 段階 1。CPU 1 個で、シェアウェア版（第 1 話）のタイトル・デモ再生・
メニュー・新しいゲーム・セーブ・ロードが実機でも動く。3D を複数 CPU で縦の帯に分けて描き、効果音（PCM）と曲（OPLL）つきで
timedemo は 37.7 fps（音なしは 39.2 fps、1 CPU は約 8.6 fps。ゲームは 1 秒 35 ティック）。**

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

### 複数 CPU で 3D を描く（doom-hobicom から写した）

DOOM の移植と同じ形。工夫とハマったことは doom-hobicom の `docs/hobicom-smp-tips.md`。

- 3D を縦の帯に分け、CPU k（CPU0 も）が帯 k を描く（`hobicom/smp.c`）。帯の幅は前のフレームの各 CPU の時間から決め直す
  （`-hbnobal` で等分のまま）。`-hbcpus N` で描く CPU の数を減らせる
- **描画の状態を CPU ごとに**: 描画のファイル（`r_bsp` / `r_segs` / `r_plane` / `r_things` / `r_draw` / `r_main` / `m_fixed`、
  `hobicom/r_strip.c` / `r_hbsmp.c`）を `ld -r` でまとめ、中で定義している名前に `hbK_` を付けた複製を 16 個作る
  （`hobicom/mkcopies.sh`）。C は書き換えない。複製の `.bss`（大きい表を除く約 15KB）は CPU k の専用メモリへ（`heretic.ld.S` の `.iramK`）
- **複製でも元の変数を見せる物**（DOOM には無かった）: 描画のファイルで定義していて、ゲームの側が書き、描画の側が読む変数。
  複製で名前を付け替えると、複製はいつまでも古い値を見る。描画のファイルの変数のうち描画の外から使われている物を
  `nm` で洗い出して、2 つが当たった:
  - `skytexture`（空。`g_game.c` が面ごとに書く）
  - `screenblocks`（画面の大きさ。メニューと設定ファイルが書き、`R_SetupFrame` が毎フレーム読む（上下を見るときの中心の高さ））

  `mkcopies.sh` の `SHARED` に並べ、名前を付け替えずに複製の中の定義を弱く（weak）する（元の強い定義が使われる）。
  そのため描画のファイルは `-fno-common` で組む（「共通」の形の変数は弱くできないし、`.bss.名前` の節にならない）
- **複数 CPU のときに CPU0 が代わりにやること**（`hobicom/layers.c`）: 元の `R_RenderPlayerView` が動かないので、その中の
  `R_SetupFrame` がやっていた「画面の枠を描く」と「`viewx` / `viewy` / `viewangle` を入れる（音の位置に使う）」。
  複製の中の枠の印は別物でいつも偽なので、複製が枠を描くことはない
- 描画のファイルの変更（`HOBICOM`）: 帯の外を最初から塞ぐ（`r_bsp.c`）、物体と武器を帯で切る（`r_things.c`）、
  「この sector の物体はもう足した」の印を複製ごとの配列に（`r_things.c`）、床・天井の表を消すのは帯の列だけ（`r_plane.c`）、
  縦 1 列で次の行へ進む量を複製ごとに（`r_draw.c` の柱と、**`r_plane.c` の空**。Heretic は空を `R_DrawPlanes` の中で直接描く）
- 絵の読み込み: CPU1 以降は SD もゾーンも触れないので、`W_CacheLumpNum` を包んで読み込み済みならそのまま返し、
  読むときは `PU_STATIC`（捨てない）。複数 CPU で描く前に床・物体・壁を全部読む（QEMU で約 0.1 秒）
- CPU0 の 1ms の割り込み（ベクタ 0x41）が共有メモリに時計を写す（CPU1 以降はタイマーが見えない。帯の幅の調整に使う）
- 終わると UART とテキスト面に `hb ms/frame: all / 3d / wait3d / draw / idle / other`、`hb tics/frame`、CPU ごとの
  `ms to finish / last% / early% / width`

### 音（doom-hobicom から写した）

- **効果音** `hobicom/sound.c`: PCM プレイヤは 1 本なので、CPU0 の 1ms の割り込みで鳴っている効果音を 8kHz 16bit に混ぜ、
  DDR3 の輪のバッファを PCM プレイヤでループ再生する。効果音は起動時に全部 8kHz の signed 8bit へ変換しておく。左右は使わない。
  Heretic に合わせたこと:
  - 先読み: Heretic は `lumpnum = 0` を「まだ調べていない」の印にしている（DOOM は -1）。DOOM のままだと先読みされず、
    最初に鳴らすときに SD から読んで止まる（DOOM では画面の下が跳ねた）
  - 混ぜ方を軽く: 音つきで実機 timedemo が 39.2 → 35.9 fps になった（1 フレーム約 2.3 ms）ので、1 サンプルずつ全チャンネルを
    見ていたのを、チャンネルごとに 32 サンプルまでまとめて足す形にし、鳴っていないチャンネルは飛ばす。何も鳴っていなければ書かない
    （書く先は再生し終わったときに 0 にしてある）。チャンネルは 16 → 8（Heretic の上限）
  - **割り込みと音を共有メモリへ**（`hobicom/fastmem.c`、`heretic.ld.S` の `.fast`）: 混ぜ方を軽くしても 1ms の割り込みが
    1 フレーム 1.7 ms（1 回約 60 µs）かかっていた。計算の量では説明がつかず、DDR3 の待ちと見た: 複数 CPU で 3D を描く間に
    キャッシュの中身が入れ替わり、割り込みのたびにプログラムと変数を DDR3 から読み直す。DDR3 への道は全 CPU で 1 本。
    割り込みの関数・割り込みの表・割り込みが触る変数、`sound.c` / `music.c` のプログラムと変数（約 10.8KB）を共有メモリ
    （`0x0203_0080-`、キャッシュを通らない。ほかの CPU は待っている間に連絡欄を見に来るだけ）に置く。中身は DDR3 に積み、
    起動時に写す。音を貯める輪のバッファは PCM プレイヤが DDR3 から読むので DDR3 のまま。割り算・浮動小数の補助（libgcc など）は
    置かない（ほかの CPU の描画も呼ぶので、8 CPU が共有メモリから命令を読み合うことになる）。
    リンカスクリプトで `FAST_FILES(節)` と書くと、プリプロセッサの展開で最後のファイル以外が「全部の節」になり、輪のバッファまで
    共有メモリに入った（ファイルごとに書いて直した）
  - 返す番号（handle）をチャンネル + 1 に。Heretic の `s_sound.c` は handle が 0 なら「鳴らしていない」と見るので、チャンネル 0 の
    音を止めたり、動く音の大きさを変えたりできなかった（Chocolate Doom の SDL 版も同じ。元の DMX は 0 を返さない）
- **曲** `hobicom/music.c`（そのまま写した）: MUS を OPLL で鳴らす。リズムモードでメロディ 6 音 + 打楽器 5 種。GM の楽器を OPLL の
  15 音色に表 1 枚で割り当てる。Heretic の曲は全部 MUS
- 終わりに `hb audio peak: opll max / avg / pcm max / avg`。`hb ms/frame` の最後の `(isr N)` は 1ms の割り込み（効果音を混ぜる・曲を進める）の時間（ほかの項目の中に入っている）。`-nosound` / `-nomusic` / `-nosfx` で止める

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
| `hobicom/layers.c` / `hobicom/hb.h` | `hobicom/layers.c` / `hobicom/hb.h`（wipe を除いた。枠の 2 つと、複数 CPU のときに CPU0 が代わりにやることを足した） |
| `hobicom/smp.c` / `r_hbsmp.c` / `r_strip.c` / `mkcopies.sh` / `render_copies.h` | 同じ名前のファイル（`r_hbsmp.c` はスペクターのゆらぎを除き空の初期化を足した、`mkcopies.sh` は `SHARED` を足した） |
| `hobicom/sound.c` / `hobicom/music.c` | 同じ名前のファイル（`sound.c` は先読みと handle を Heretic に合わせた） |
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

### 複数 CPU で 3D を描く（2026-12-02、QEMU）

- 表示なしの `-timedemo demo1` が 1 CPU / 8 CPU（`-smp 8`）とも最後まで回る。CPU1 以降が読み込み済みでない絵に当たった回数は 0
- `-hbstripcheck N`（毎フレーム「分けずに描く」と「N 本 / 複数 CPU で描く」を両方描いて違う画素を数える。いちばん違った
  フレームの両方の絵を SD の `/CHKFULL.RAW` / `/CHKSTRIP.RAW` に書く）:

  | 描き方 | 違いのあったフレーム | 違う画素（合計） | 1 フレームの最大 |
  |---|---|---|---|
  | 1 CPU、4 本の帯 | 2726 / 2734 | 4,166,351 | 6,001 |
  | 8 CPU | 2726 / 2734 | 5,672,635 | 7,092 |

  違いは**いちばん左の帯より右の床と天井だけ**（いちばん違ったフレームの絵を取り出して確かめた）。DOOM と同じく、床・天井は
  行の左端でテクスチャの位置を計算し直す（`R_MapPlane`）ので、行が帯で切れると丸めの分だけ 1 テクセルずれる。並べても見分けは
  つかない。壁・物体・武器・空は 1 画素も違わない。DOOM（4 本で 1,327,318）より多いのは Heretic の床の模様が細かいからと見ている
- 画面あり（8 CPU）: メニュー、ゲーム、画面を小さくしたとき（枠）、全画面
- 1 CPU の表示なしのハッシュは、レイヤに分けた版（`6dcf3c22`）から `b3526895` に変わった。1 フレームごとのハッシュと絵を
  比べると、2203 枚目の 1 画素（範囲の外を読んだ所に、プログラムの大きさで変わるメモリの中身が混ざる。doom-hobicom の README の
  「ハッシュは同じ .SYS どうしでしか比べられない」）だけで、2600 枚目は同じ。デモの進み方はずれていない
- 調べる用に足した物（表示なし版）: `-hbhashevery N`（N フレームごとにハッシュ）、`-hbdump N`（N 枚目の絵を SD の `/FRAME.RAW` に）

### 音（2026-12-02、QEMU）

- QEMU の WAV 録音（`-audiodev wav`）で、`-nosfx`（曲だけ）はタイトルから曲が鳴る（スペクトログラムで音の高さが動いている）、
  `-nomusic`（効果音だけ）はデモが始まってから効果音が鳴る。どちらも 1 秒ごとの大きさが 0 にならずに続く

## 確かめたこと（2026-12-02、実機）

- 起動してデモが再生される。キーボードで操作でき、セーブとロードも動く。FC パッドはまだ試していない
- レイヤに分けた版: 画面の大きさを変える、全画面、自動地図
- 音: timedemo で曲と効果音を聴いて、違和感なし
- 音の大きさ（timedemo の終わりの `hb audio peak`、100ms ごとのピークの最大 / 平均）: opll 25032 / 11100、pcm 32768 / 12205。
  曲と効果音の平均がほぼ同じで釣り合っている（DOOM の移植で OPLL を 6dB 絞ったあとと同じくらい）。pcm の最大は振り切れている
  （大きい音が重なった瞬間。聴いて気になる所はなかった）

| 日付 | 環境 | 結果 |
|---|---|---|
| 2026-12-02 | 実機 1 CPU（CPU 専用メモリに描いて DMA、スタックは共有メモリ、`.fasttext` なし） | `timed 2734 gametics in 10872 realtics (8.801509 fps)`、`hb: 2734 tics, 2734 frames in 310307 ms` |
| 2026-12-02 | 実機 1 CPU（dd76104、3D と 2D を別のレイヤに） | 約 8.6 fps（2D の作業用バッファの塗りと転送が 1 フレームに 1 回ずつ増えた分） |
| 2026-12-02 | 実機 全 CPU（88d6ac3、複数 CPU で 3D を帯に分けて描く） | `39.185 fps`。`hb ms/frame: all 25.2 / 3d 10.3 / wait3d 2.0 / draw 0.4 / idle 0.0 / other 12.4`、`hb tics/frame: 0 0 / 1 2733 / 2 0 / 3+ 0` |
| 2026-12-02 | 実機 全 CPU（354d612、効果音と曲つき） | 35.9 fps（音なしの 39.2 fps から 1 フレーム約 2.3 ms 増えた。CPU0 の 1ms の割り込みで効果音を混ぜて曲を進める分） |
| 2026-12-02 | 実機 全 CPU（ea2ae65、効果音の混ぜ方を軽く） | 37.36 fps、1ms の割り込み（isr）は 1 フレーム 1.7 ms |
| 2026-12-02 | 実機 全 CPU（9cf8ae0、割り込みと音を共有メモリへ） | 37.673 fps、isr 0.9 ms（1.7 ms から半分。fps は 0.3 しか上がらない: CPU0 がほかの CPU を待つ時間に吸われる分がある） |

複数 CPU の版の 1 フレーム 25.2 ms のうち、3D（CPU0 の帯）10.3 ms とほかの CPU を待つ 2.0 ms より、other（ゲームを進める・
2D を描くなど）12.4 ms の方が大きい。DOOM の同じ版は other 6.2 ms だった。次に速くするならここ（中身はまだ数えていない）。

DOOM の移植の同じ形の版（`.fasttext` なし、freedoom2 demo1）は 6.8 fps だった。デモもマップも違うので、そのまま比べられない。

## まだのこと

1. デモが一周するか、FC パッド
2. デモが原作と同じに再生されているかを確かめる（ほかの機械で同じソースを組んで、終わりのプレイヤーの位置などを比べる）
3. レベルの終わりの集計画面（パッチの幅のエンディアンを直した所）
4. other（12.4 ms、DOOM の倍）の中身を数える。ステータスバーなど 2D を毎フレーム描き直しているか、ゲームを進める方か
5. 曲を原作の AdLib の音色にする（dbopl）のは今は考えない（OPLL で違和感なし）
6. 設定ファイルの名前: 起動のログが `saving config in .heretic.cfg` と言う（設定のディレクトリ `.` と `heretic.cfg` が `/` 無しでつながる）。
   8.3 名で保存できるか確かめる
7. 起動画面（DOS の文字画面 `LOADING`）をほびこんのテキスト面に出す（あれば楽しい）
