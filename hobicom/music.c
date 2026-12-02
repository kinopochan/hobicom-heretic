/* music.c -- 音楽: DOOM / Heretic の楽譜 (MUS、または標準 MIDI ファイル) を OPLL (YM2413 互換) で鳴らす
 *
 * doom-hobicom の hobicom/music.c をそのまま写した (Heretic の曲は全部 MUS)。
 *
 * 原作の AdLib (OPL2) は 9 音で、音色を音ごとに作れた (WAD の GENMIDI)。OPLL は決まった 15 音色と自作の 1 音色
 * だけなので、GM の楽器を近い音色に割り当てる (gm2opll、音色はある程度あきらめて曲になれば良し)。
 * リズムモードを使う: メロディ 6 音 (チャンネル 0-5) + 打楽器 5 種 (バスドラム・スネア・タム・シンバル・ハイハット、
 * チャンネル 6-8)。打楽器のチャンネル (MUS は 15、MIDI は 9) の GM の鍵盤番号を 5 種に振り分ける (drum_of)。
 * 元の DOOM の WAD は MUS、Freedoom は MIDI ("MThd")。どちらも同じ鳴らし方 (note_on / note_off / チャンネルの楽器・
 * 音量・ピッチベンド) に流す。
 * メロディは空いている音を使い、空きが無ければ一番古い音を止めて使う。
 *
 * 進めるのは CPU0 の 1ms の割り込み (hobicom_main.c の tick_isr から hb_music_tick)。進める量は割り込みの
 * 回数ではなく、前回からの経過時間 (TMR_US) で決める (割り込みが止まったり抜けたりしても曲の速さが変わらない。
 * 回数で数えていたら、QEMU でホストが忙しいときに遅くなった)。MUS は 1 秒 140 刻み、MIDI は 4 分音符の刻み
 * (division) とテンポ (4 分音符の µs、meta 0x51) から。
 * OPLL への書き込みは 8 段の FIFO 越しで、満杯なら待つ (割り込みの中で少し待つことがある)。
 *
 * MUS の形式: "MUS\x1A"、楽譜の長さ・先頭 (16bit LE) ... 楽譜はイベントの列。1 バイト目 = [7] 後ろに待ち時間
 * [6:4] 種類 [3:0] チャンネル。0 = 音を止める (鍵盤)、1 = 鳴らす ([7] 音量が続く)、2 = ピッチベンド (128 = 中央、
 * ±2 半音)、3 = システム (10 / 11 = 全部止める)、4 = コントローラ (0 = 楽器、3 = 音量)、5 = 小節 (無視)、6 = 終わり。
 * 待ち時間は 7bit ずつの可変長 ([7] = 続く)。
 * MIDI: "MThd" (形式 0 / 1、トラック数、division) と "MTrk" の列。トラックごとに読み進め、刻みが来たものから鳴らす。
 * ピッチベンドは ±2 半音。コントローラは 7 (音量)、121 (リセット)、120 / 123 (全部止める) だけ見る。
 */
#include <math.h>
#include <stdint.h>
#include <string.h>
#include "doomtype.h"
#include "i_sound.h"

typedef volatile uint32_t vu32;
#define AUD_OPLL (*(vu32 *)0x03000010u)   /* {reg[7:0], data[7:0]} */
#define TMR_US   (*(vu32 *)0x0200000Cu)   /* CPU0 の µs のタイマー */

#define NMEL   6                  /* メロディの音 (OPLL のチャンネル 0-5) */
#define TICKHZ 140

static void opll(int reg, int val) { AUD_OPLL = ((uint32_t)reg << 8) | (uint32_t)(val & 0xFF); }

/* GM の楽器 (0-127) → OPLL の音色 (1 バイオリン 2 ギター 3 ピアノ 4 フルート 5 クラリネット 6 オーボエ 7 トランペット
 * 8 オルガン 9 ホルン 10 シンセ 11 ハープシコード 12 ビブラフォン 13 シンセベース 14 ウッドベース 15 エレキギター) */
static const uint8_t gm2opll[128] = {
    3, 3, 3, 3, 3, 3, 11, 11,           /* ピアノ (6 ハープシコード 7 クラビネット) */
    12, 12, 12, 12, 12, 12, 12, 12,     /* 鍵盤打楽器 */
    8, 8, 8, 8, 8, 8, 8, 8,             /* オルガン */
    2, 2, 15, 15, 15, 15, 15, 2,        /* ギター (26-30 エレキ・歪み) */
    14, 14, 13, 14, 13, 13, 13, 13,     /* ベース */
    1, 1, 1, 14, 1, 2, 2, 14,           /* 弦 (43 コントラバス 45 ピチカート 46 ハープ 47 ティンパニ) */
    1, 1, 10, 10, 8, 8, 10, 7,          /* アンサンブル (52-54 合唱はオルガン) */
    7, 9, 9, 7, 9, 7, 10, 10,           /* 金管 */
    5, 5, 5, 5, 6, 6, 6, 5,             /* リード (サックスはクラリネット) */
    4, 4, 4, 4, 4, 4, 4, 4,             /* 笛 */
    10, 10, 10, 10, 10, 10, 10, 10,     /* シンセリード */
    10, 10, 10, 10, 10, 10, 10, 10,     /* シンセパッド */
    10, 10, 10, 10, 10, 10, 10, 10,     /* シンセ効果 */
    2, 2, 2, 11, 12, 6, 1, 6,           /* 民族楽器 */
    12, 12, 12, 12, 14, 14, 13, 10,     /* 打楽器的なもの */
    10, 10, 10, 10, 10, 10, 10, 10,     /* 効果音 */
};

/* GM の打楽器 (鍵盤番号) → リズムの種類 (0x0E のビット: 4 BD 3 SD 2 TOM 1 CYM 0 HH) */
static int drum_of(int key)
{
    switch (key) {
    case 35: case 36:                           return 4;   /* バスドラム */
    case 37: case 38: case 39: case 40:         return 3;   /* スネア・手拍子 */
    case 41: case 43: case 45: case 47: case 48: case 50:
    case 56: case 60: case 61: case 62: case 63: case 64:
    case 65: case 66: case 76: case 77:         return 2;   /* タム・コンガなど */
    case 49: case 51: case 52: case 53: case 55: case 57: case 59:
                                                return 1;   /* シンバル */
    case 42: case 44: case 46: case 54: case 69: case 70: case 75:
                                                return 0;   /* ハイハット・タンバリンなど */
    default:                                    return 3;
    }
}

/* ---- 音の高さ ----
 * F-Number = f * 2^(20 - block) / 49716 (OPLL のサンプル周期 = 3.579545MHz / 72)。MIDI の鍵盤 n = 12k + s は block = k、
 * fnum = fn12[s] (172〜325) から。ピッチベンドは 1/32 半音ごとの倍率 (bendmul、Q16) を掛ける */
static uint16_t fn12[12];
static uint32_t bendmul[129];     /* 0 = -2 半音、64 = そのまま、128 = +2 半音 */
static uint8_t att[128];          /* 大きさ (0-127) → OPLL の減衰 (0 = 最大、15 = 最小、3dB ずつ) */

static void tables_init(void)
{
    int i;
    for (i = 0; i < 12; i++)      /* 鍵盤 60 + i を block 5 で */
        fn12[i] = (uint16_t)(440.0f * powf(2.0f, (60 + i - 69) / 12.0f) * 32768.0f / 49716.0f + 0.5f);
    for (i = 0; i <= 128; i++)
        bendmul[i] = (uint32_t)(65536.0f * powf(2.0f, (i - 64) / (12.0f * 32.0f)) + 0.5f);
    att[0] = 15;
    for (i = 1; i < 128; i++) {
        int a = (int)(-20.0f * log10f(i / 127.0f) / 3.0f + 0.5f);
        att[i] = (uint8_t)(a > 15 ? 15 : a);
    }
}

/* 鍵盤 + ベンド (1/32 半音、-64..+64 = ±2 半音) → {block, fnum} を書く値 */
static void note_freq(int note, int b8, int *blk, int *fn)
{
    int n = note + (b8 >= 0 ? b8 / 32 : -((-b8 + 31) / 32));
    int frac = b8 - (n - note) * 32;              /* 0..31 */
    int k, s;
    uint32_t f;
    if (n < 0) n = 0;
    if (n > 127) n = 127;
    k = n / 12; s = n % 12;                       /* fn12 は鍵盤 60-71 (k = 5) を block 5 で。block = k */
    f = (uint32_t)fn12[s] * bendmul[64 + frac] >> 16;
    while (k > 7) { f <<= 1; k--; }
    while (f > 511) { f >>= 1; k++; }
    if (k < 0) { f >>= -k; k = 0; }
    if (k > 7) { k = 7; f = 511; }
    *blk = k;
    *fn = (int)f;
}

/* ---- 再生の状態 ---- */
struct mchan { int instr, vol, bend, lastvel; };      /* bend は 1/32 半音 */
struct voice { int on, ch, note, age, vel; };

static struct mchan mch[16];
static struct voice vo[NMEL];
static int age_ctr;
static int mus_vol = 100;         /* SetMusicVolume (0-127) */
static int drum_ch = 15;          /* 打楽器のチャンネル (MUS 15、MIDI 9) */

static const byte *song, *score, *pos, *score_end;
static volatile int playing;      /* 1 = 割り込みが進める */
static int paused, looping;
static int wait;                  /* 次のイベントまでの刻み */
static uint32_t acc;              /* MUS: 経過 µs × 140 の端数 (1000000 で 1 刻み) */
static uint32_t last_us;          /* 前回の hb_music_tick の TMR_US */

/* 音の大きさ → OPLL の減衰。音楽の音量 (メニュー、既定 8 / 15 = 64) は既定を基準にして、それより小さいときだけ
 * 減衰を足す。いつも LEVEL_ATT 段 (3dB ずつ) 絞る: 実機の OPLL の出口 (vm2413_accum) は大きく、絞らないと
 * 100ms ごとのピークの平均が 22248、最大は飽和していた (playdemo、2026-11-06) */
#define LEVEL_ATT 2
static int level(int vel, int ch)
{
    int v = vel * mch[ch].vol / 127, a;
    a = att[v < 0 ? 0 : v > 127 ? 127 : v] + LEVEL_ATT;
    if (mus_vol < 64)
        a += mus_vol ? att[mus_vol * 2] : 15;
    return a > 15 ? 15 : a;
}

static void voice_off(int i)
{
    int blk, fn;
    if (!vo[i].on) return;
    note_freq(vo[i].note, mch[vo[i].ch].bend, &blk, &fn);
    opll(0x20 + i, (blk << 1) | (fn >> 8));       /* キーを離す */
    vo[i].on = 0;
}

static void voice_on(int i, int ch, int note, int vel)
{
    int blk, fn;
    if (vo[i].on) voice_off(i);
    note_freq(note, mch[ch].bend, &blk, &fn);
    opll(0x30 + i, (gm2opll[mch[ch].instr & 127] << 4) | level(vel, ch));
    opll(0x10 + i, fn & 0xFF);
    opll(0x20 + i, 0x10 | (blk << 1) | (fn >> 8));
    vo[i].on = 1; vo[i].ch = ch; vo[i].note = note; vo[i].vel = vel; vo[i].age = ++age_ctr;
}

static int rhythm_on;             /* 0x0E の下 5 ビット (鳴らしている打楽器) */

static void drum_hit(int key, int vel)
{
    int d = drum_of(key), a = level(vel, drum_ch);
    switch (d) {                  /* リズムの音量: 0x36 下 = BD、0x37 上 = HH 下 = SD、0x38 上 = TOM 下 = CYM */
    case 4: opll(0x36, a); break;
    case 3: case 0: {
        static int hh = 0, sd = 0;
        if (d == 3) sd = a; else hh = a;
        opll(0x37, (hh << 4) | sd);
        break;
    }
    default: {
        static int tom = 0, cym = 0;
        if (d == 2) tom = a; else cym = a;
        opll(0x38, (tom << 4) | cym);
        break;
    }
    }
    rhythm_on &= ~(1 << d);
    opll(0x0E, 0x20 | rhythm_on);                 /* いったん離してから叩く */
    rhythm_on |= 1 << d;
    opll(0x0E, 0x20 | rhythm_on);
}

static void note_on(int ch, int note, int vel)
{
    int i, best = 0;
    if (ch == drum_ch) {
        drum_hit(note, vel);
        return;
    }
    for (i = 0; i < NMEL; i++)
        if (!vo[i].on) { best = i; goto found; }
    for (i = 1; i < NMEL; i++)    /* 空きが無い: 一番古い音を使う */
        if (vo[i].age < vo[best].age) best = i;
found:
    voice_on(best, ch, note, vel);
}

static void note_off(int ch, int note)
{
    int i;
    if (ch == drum_ch) {
        rhythm_on &= ~(1 << drum_of(note));
        opll(0x0E, 0x20 | rhythm_on);
        return;
    }
    for (i = 0; i < NMEL; i++)
        if (vo[i].on && vo[i].ch == ch && vo[i].note == note)
            voice_off(i);
}

static void all_off(void)
{
    int i;
    for (i = 0; i < NMEL; i++)
        voice_off(i);
    rhythm_on = 0;
    opll(0x0E, 0x20);
}

static void chan_retune(int ch)   /* ピッチベンドが変わったら、鳴っている音の高さを変える */
{
    int i, blk, fn;
    for (i = 0; i < NMEL; i++)
        if (vo[i].on && vo[i].ch == ch) {
            note_freq(vo[i].note, mch[ch].bend, &blk, &fn);
            opll(0x10 + i, fn & 0xFF);
            opll(0x20 + i, 0x10 | (blk << 1) | (fn >> 8));
        }
}

static void chan_revol(int ch)    /* 音量が変わったら、鳴っている音の大きさを変える */
{
    int i;
    for (i = 0; i < NMEL; i++)
        if (vo[i].on && vo[i].ch == ch)
            opll(0x30 + i, (gm2opll[mch[ch].instr & 127] << 4) | level(vo[i].vel, ch));
}

static void chans_reset(void)
{
    int i;
    for (i = 0; i < 16; i++) {
        mch[i].instr = 0; mch[i].vol = 100; mch[i].bend = 0; mch[i].lastvel = 100;
    }
}

/* ---- MUS ---- */
/* イベントを 1 つ進める。終わりまで来たら 0 */
static int do_event(void)
{
    int b, type, ch, d;
    if (pos >= score_end)
        return 0;
    b = *pos++;
    type = (b >> 4) & 7;
    ch = b & 15;
    switch (type) {
    case 0:
        note_off(ch, *pos++ & 127);
        break;
    case 1:
        d = *pos++;
        if (d & 0x80)
            mch[ch].lastvel = *pos++ & 127;
        note_on(ch, d & 127, mch[ch].lastvel);
        break;
    case 2:
        mch[ch].bend = (*pos++ - 128) / 2;        /* 0-255 (128 = 中央、±2 半音) → 1/32 半音 */
        chan_retune(ch);
        break;
    case 3:
        d = *pos++;
        if (d == 10 || d == 11)
            all_off();
        break;
    case 4: {
        int c = *pos++, v = *pos++ & 127;
        if (c == 0) mch[ch].instr = v;
        else if (c == 3) { mch[ch].vol = v; chan_revol(ch); }
        break;
    }
    case 5:
        break;
    case 6:
        return 0;
    default:
        break;
    }
    if (b & 0x80) {               /* 待ち時間 */
        int t = 0;
        do { d = *pos++; t = (t << 7) | (d & 127); } while (d & 0x80);
        wait = t;
    }
    return 1;
}

/* ---- MIDI ---- */
#define MAXTRK 32
struct trk { const byte *p, *end; uint32_t next; int run, done; };
static struct trk trk[MAXTRK];
static int ntrk, is_midi;
static uint32_t division, tempo, now_tick, macc;   /* macc: µs × division の端数 */

static uint32_t vlq(const byte **pp, const byte *end)
{
    uint32_t v = 0;
    int b;
    do {
        if (*pp >= end) return v;
        b = *(*pp)++;
        v = (v << 7) | (b & 127);
    } while (b & 0x80);
    return v;
}

static uint32_t be32(const byte *p) { return ((uint32_t)p[0] << 24) | (p[1] << 16) | (p[2] << 8) | p[3]; }

/* トラックの頭を読む。0 = 形式が違う */
static int midi_open(const byte *d, int len)
{
    const byte *p = d, *end = d + len;
    int i, n;
    if (len < 14 || memcmp(p, "MThd", 4) != 0) return 0;
    n = (p[10] << 8) | p[11];
    division = (p[12] << 8) | p[13];
    if (division & 0x8000) return 0;              /* SMPTE の刻みは使わない */
    p += 8 + be32(p + 4);
    ntrk = 0;
    for (i = 0; i < n && p + 8 <= end && ntrk < MAXTRK; i++) {
        uint32_t l = be32(p + 4);
        if (memcmp(p, "MTrk", 4) == 0) {
            trk[ntrk].p = p + 8;
            trk[ntrk].end = p + 8 + l > end ? end : p + 8 + l;
            ntrk++;
        }
        p += 8 + l;
    }
    return ntrk > 0;
}

static const byte *midi_song;
static int midi_len;

static void midi_rewind(void)
{
    int i;
    midi_open(midi_song, midi_len);
    for (i = 0; i < ntrk; i++) {
        trk[i].run = 0;
        trk[i].done = 0;
        trk[i].next = vlq(&trk[i].p, trk[i].end);
    }
    tempo = 500000;
    now_tick = 0;
    macc = 0;
}

/* トラック t のイベントを 1 つ */
static void midi_event(struct trk *t)
{
    int st, ch, a, b;
    if (t->p >= t->end) { t->done = 1; return; }
    st = *t->p;
    if (st & 0x80) t->p++; else st = t->run;      /* ランニングステータス */
    if (st < 0xF0) t->run = st;
    ch = st & 15;
    switch (st & 0xF0) {
    case 0x80: a = *t->p++; t->p++; note_off(ch, a); break;
    case 0x90: a = *t->p++; b = *t->p++; if (b) note_on(ch, a, b); else note_off(ch, a); break;
    case 0xA0: t->p += 2; break;
    case 0xB0:
        a = *t->p++; b = *t->p++;
        if (a == 7) { mch[ch].vol = b; chan_revol(ch); }
        else if (a == 120 || a == 123) all_off();
        else if (a == 121) { mch[ch].bend = 0; chan_retune(ch); }
        break;
    case 0xC0: mch[ch].instr = *t->p++; break;
    case 0xD0: t->p++; break;
    case 0xE0:
        a = *t->p++; b = *t->p++;
        mch[ch].bend = (((b << 7) | a) - 8192) / 128;     /* ±8192 = ±2 半音 → 1/32 半音 */
        chan_retune(ch);
        break;
    default:
        if (st == 0xFF) {                         /* メタ */
            int type = *t->p++;
            uint32_t l = vlq(&t->p, t->end);
            if (type == 0x51 && l == 3) tempo = ((uint32_t)t->p[0] << 16) | (t->p[1] << 8) | t->p[2];
            if (type == 0x2F) { t->done = 1; return; }
            t->p += l;
        } else if (st == 0xF0 || st == 0xF7) {
            uint32_t l = vlq(&t->p, t->end);
            t->p += l;
        } else {
            t->done = 1;          /* 知らない形: このトラックはおしまい */
            return;
        }
    }
    if (t->p >= t->end) { t->done = 1; return; }
    t->next += vlq(&t->p, t->end);
}

/* us µs ぶん進める。全部のトラックが終わったら 0 */
static int midi_tick(uint32_t us)
{
    int i, live = 0, n = 0;
    macc += us * division;                        /* 1 刻み = tempo / division µs */
    while (macc >= tempo) {
        macc -= tempo;
        now_tick++;
    }
    for (i = 0; i < ntrk; i++) {
        struct trk *t = &trk[i];
        while (!t->done && t->next <= now_tick && ++n < 1000)
            midi_event(t);
        if (!t->done) live = 1;
    }
    return live;
}

/* 1ms ごと (CPU0 の割り込みの中) */
void hb_music_tick(void)
{
    int n = 0;
    uint32_t now = TMR_US, us = now - last_us;
    last_us = now;
    if (!playing || paused) return;
    if (us > 100000u) us = 100000u;   /* 長く止まっていた (SD を読んでいた) ら、一気に進めすぎない */
    if (is_midi) {
        if (!midi_tick(us)) {
            all_off();
            if (!looping) { playing = 0; return; }
            chans_reset();
            midi_rewind();
        }
        return;
    }
    acc += us * TICKHZ;
    while (acc >= 1000000u) {     /* 1 刻みずつ */
        acc -= 1000000u;
        if (wait > 0 && --wait > 0)
            continue;
        while (wait == 0) {
            if (++n > 1000) {     /* 待ち時間の無い楽譜 (壊れている) で割り込みから出られなくならないように */
                playing = 0;
                all_off();
                return;
            }
            if (!do_event()) {
                all_off();
                if (!looping) { playing = 0; return; }
                pos = score;
                chans_reset();
                wait = 0;
            }
        }
    }
}

/* ---- doomgeneric の音楽 (music_module_t) ---- */
static boolean mus_init(void)
{
    int i;
    tables_init();
    for (i = 0; i < 0x40; i++)
        opll(i, 0);
    opll(0x0E, 0x20);             /* リズムモード */
    opll(0x16, 0x20); opll(0x26, 0x05);   /* リズムのチャンネルの高さ (YM2413 の資料の推奨値) */
    opll(0x17, 0x50); opll(0x27, 0x05);
    opll(0x18, 0xC0); opll(0x28, 0x01);
    opll(0x36, 0); opll(0x37, 0); opll(0x38, 0);
    return true;
}

static void mus_shutdown(void)
{
    playing = 0;
    all_off();
}

static void mus_volume(int v)
{
    mus_vol = v < 0 ? 0 : v > 127 ? 127 : v;
}

static void mus_pause(void)  { paused = 1; }
static void mus_resume(void) { paused = 0; }

/* 曲の形式を覚えておく (RegisterSong の返す handle) */
static struct song { const byte *d; int len, midi; } songs[4];
static int song_next;

static void *mus_register(void *data, int len)
{
    const byte *d = data;
    struct song *h;
    if (len >= 16 && memcmp(d, "MUS\x1a", 4) == 0) {
    } else if (len >= 14 && memcmp(d, "MThd", 4) == 0) {
    } else
        return NULL;
    h = &songs[song_next++ & 3];
    h->d = d;
    h->len = len;
    h->midi = d[0] == 'M' && d[1] == 'T';
    return h;
}

static void mus_unregister(void *h) { (void)h; }

static void mus_play(void *handle, boolean loop)
{
    const struct song *h = handle;
    const byte *d;
    int slen, sstart;
    playing = 0;
    all_off();
    if (!h)
        return;
    d = h->d;
    looping = loop;
    paused = 0;
    chans_reset();
    if (h->midi) {
        is_midi = 1;
        drum_ch = 9;
        midi_song = d;
        midi_len = h->len;
        midi_rewind();
        if (ntrk)
            playing = 1;
        return;
    }
    is_midi = 0;
    drum_ch = 15;
    slen = d[4] | (d[5] << 8);
    sstart = d[6] | (d[7] << 8);
    song = d;
    score = d + sstart;
    score_end = score + slen;
    pos = score;
    looping = loop;
    paused = 0;
    wait = 0;
    acc = 0;
    chans_reset();
    playing = 1;                  /* 最後に (割り込みはこれを見て進める) */
}

static void mus_stop(void)
{
    playing = 0;
    all_off();
}

static boolean mus_playing(void) { return playing; }

static snddevice_t mus_devices[] = { SNDDEVICE_SB, SNDDEVICE_PAS, SNDDEVICE_GUS, SNDDEVICE_WAVEBLASTER,
                                     SNDDEVICE_SOUNDCANVAS, SNDDEVICE_AWE32, SNDDEVICE_ADLIB, SNDDEVICE_GENMIDI };

music_module_t DG_music_module = {
    mus_devices, sizeof(mus_devices) / sizeof(mus_devices[0]),
    mus_init, mus_shutdown, mus_volume, mus_pause, mus_resume, mus_register, mus_unregister,
    mus_play, mus_stop, mus_playing, NULL,
};
