/* sound.c -- 効果音 (PCM プレイヤ、8kHz 16bit) の doomgeneric のつなぎ (音楽は music.c)
 *
 * doom-hobicom の hobicom/sound.c から写して Heretic に合わせた。違うところ:
 *   - 先読み (snd_cache): Heretic は lumpnum = 0 を「まだ調べていない」の印にしている (DOOM は -1)。0 以下なら名前から探す
 *     (DOOM のままだと先読みされず、最初に鳴らすときに SD から読んで止まる)
 *   - 混ぜ方を軽く (割り込みの時間が 1 フレーム約 2.3 ms 増えて、実機 timedemo が 39.2 → 35.9 fps になった):
 *     1 サンプルずつ全チャンネルを見ていたのを、チャンネルごとに何サンプルかまとめて足す形にし、鳴っていない
 *     チャンネルは 1 回で飛ばす。何も鳴っていなければ書かない (書く先は再生し終わったときに 0 にしてある)。
 *     チャンネルは 8 (Heretic の S_Init が snd_Channels を 8 までに抑える)
 *   - 返す番号 (handle) を チャンネル + 1 に。Heretic の s_sound.c は handle が 0 なら「鳴らしていない」と見るので、
 *     チャンネル 0 の音を止めたり、動く音の大きさを変えたりできなかった (Chocolate Doom の SDL 版も同じ。
 *     元の DMX は 0 を返さない)
 *
 * ほびこんの PCM プレイヤ (SDK の docs) は 1 本だけで、DDR3 のサンプルを 8kHz / 16kHz で読む。
 * DOOM は効果音を同時に何個も鳴らすので、CPU で混ぜてから PCM プレイヤに渡す:
 *   - DDR3 に輪のバッファ (RING 個のサンプル、16bit signed) を置き、PCM プレイヤでループ再生する
 *   - CPU0 の 1ms の割り込み (hobicom_main.c の tick_isr) から hb_sound_tick を呼び、再生位置 (PCM_POS) の
 *     LEAD サンプル先まで混ぜて書く。再生し終わった所は 0 にする (割り込みが長く止まっても、古い音を繰り返さず
 *     無音になる)
 *   - 効果音 (DS* の絵 = DMX 形式、多くは 11025Hz 8bit unsigned) は、起動時 (S_Init の I_PrecacheSounds) に全部
 *     8kHz の signed 8bit へ変換して取っておく (sfxinfo->driver_data)。最初に鳴らすときに SD から読んでいたら、
 *     読む間は割り込みが止まり (IOCS)、縦 1.2 倍のラスタの連鎖がそのフレームに間に合わず、メニューを開いたときや
 *     やられたときに画面の下が跳ねた (効果音を混ぜる 1ms の割り込みも止まる)
 * 左右 (sep) は使わない (出力は 1 本)。
 *
 * PCM プレイヤは DDR3 をキャッシュを通さずに読む。CPU の書き込みはライトスルーなので、書けばすぐ見える。
 * 16bit は 1 語に 2 個、[31:16] が先 (32bit で書けばバイト順は気にしなくてよい、docs/audio.md)。
 */
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "doomtype.h"
#include "i_sound.h"
#include "w_wad.h"
#include "z_zone.h"

typedef volatile uint32_t vu32;
#define AUD_PCTL  (*(vu32 *)0x03000004u)  /* [0]play [1]loop [2]rate (0 = 8kHz) [3]bit16 */
#define AUD_PSTA  (*(vu32 *)0x03000008u)  /* START (DDR3 の 32bit 語の番号、含む) */
#define AUD_PEND  (*(vu32 *)0x0300000Cu)  /* END (含まない) */
#define AUD_PPOS  (*(vu32 *)0x0300002Cu)  /* START からの語の数 */
#define AUD_PKVM  (*(vu32 *)0x0300001Cu)  /* OPLL 単体の振幅ピーク (読むとクリア) */
#define AUD_PKDAC (*(vu32 *)0x03000024u)  /* DAC + PCM の振幅ピーク (読むとクリア) */

#define RATE   8000
#define RING   2048               /* サンプル (256 ms)。偶数 */
#define LEAD   96                 /* 再生位置の何サンプル先まで混ぜておくか (12 ms) */
#define NCH    8                  /* 同時に鳴らす数の上限 (Heretic の S_Init が snd_Channels を 8 までに抑える) */
#define CHUNK  32                 /* 1 回にまとめて混ぜるサンプルの数 (偶数。割り込みのスタックに int32 × CHUNK) */

static uint32_t ring[RING / 2] __attribute__((aligned(16)));

struct sfx {                      /* 変換した効果音 (driver_data) */
    uint32_t len;
    int8_t data[];
};

struct chan {
    const struct sfx *s;          /* NULL = 止まっている (割り込みはこれだけを見て始める) */
    uint32_t pos;
    int vol;                      /* 0-127 */
};
static struct chan ch[NCH];

static int running;
static uint32_t wpos;             /* 次に書くサンプル (0..RING-1、偶数) */

/* 再生位置 (サンプル、偶数) */
static uint32_t play_pos(void)
{
    uint32_t w = AUD_PPOS;
    return (w % (RING / 2)) * 2u;
}

/* 混ぜた値を 16bit に (1 つを大きめに鳴らしたときに約 3/8 scale。2 倍だと実機で飽和が多かった) */
static inline uint32_t clip16(int32_t sum)
{
    sum = sum * 3 / 2;
    sum = sum > 32767 ? 32767 : sum < -32768 ? -32768 : sum;
    return (uint32_t)sum & 0xFFFFu;
}

/* n サンプル (偶数、CHUNK まで) 混ぜて輪のバッファの w から書く。何も鳴っていなければ書かない (そこは 0 のまま) */
static void mix_chunk(uint32_t w, uint32_t n)
{
    int32_t acc[CHUNK];
    int i, any = 0;
    uint32_t j;
    for (i = 0; i < NCH; i++) {
        const struct sfx *s = ch[i].s;
        const int8_t *d;
        uint32_t pos, m;
        int v;
        if (!s) continue;
        pos = ch[i].pos;
        m = s->len - pos;
        if (m > n) m = n;
        d = s->data + pos;
        v = ch[i].vol;
        if (!any) {               /* 最初に鳴っているチャンネルは足さずに書く (0 で埋めなくてよい) */
            for (j = 0; j < m; j++) acc[j] = d[j] * v;
            for (; j < n; j++) acc[j] = 0;
            any = 1;
        } else
            for (j = 0; j < m; j++) acc[j] += d[j] * v;
        pos += m;
        if (pos >= s->len)
            ch[i].s = NULL;
        else
            ch[i].pos = pos;
    }
    if (!any)
        return;
    for (j = 0; j < n; j += 2)
        ring[((w + j) % RING) / 2] = (clip16(acc[j]) << 16) | clip16(acc[j + 1]);
}

/* 音の大きさを測る (終わるときに hb_sound_report が出す)。100ms ごとのピークの最大と平均。実機と QEMU で
 * OPLL (音楽) と PCM (効果音) の釣り合いが違ったので、同じ物を両方で測って比べる */
static uint32_t pk_t, pk_n, pk_vm_max, pk_vm_sum, pk_pcm_max, pk_pcm_sum;
static void peak_sample(void)
{
    uint32_t v, d;
    if (++pk_t < 100) return;
    pk_t = 0;
    v = AUD_PKVM & 0xFFFFu;
    d = AUD_PKDAC & 0xFFFFu;
    pk_n++;
    pk_vm_sum += v; pk_pcm_sum += d;
    if (v > pk_vm_max) pk_vm_max = v;
    if (d > pk_pcm_max) pk_pcm_max = d;
}

void hb_sound_report(void)
{
    if (!pk_n) return;
    printf("hb audio peak: opll max %lu avg %lu / pcm max %lu avg %lu\n", (unsigned long)pk_vm_max,
           (unsigned long)(pk_vm_sum / pk_n), (unsigned long)pk_pcm_max, (unsigned long)(pk_pcm_sum / pk_n));
}

/* 1ms ごと (CPU0 の割り込みの中) */
static uint32_t last_play;
void hb_sound_tick(void)
{
    uint32_t play, ahead, p;
    if (!running) return;
    peak_sample();
    play = play_pos();
    /* 再生し終わった所を 0 に (止まっていた間に一周しても古い音を出さない) */
    for (p = last_play; p != play; p = (p + 2u) % RING)
        ring[p / 2] = 0;
    last_play = play;
    ahead = (wpos - play + RING) % RING;
    if (ahead > LEAD + 64u) {     /* 追い越された (割り込みが長く止まっていた) */
        wpos = play;
        ahead = 0;
    }
    while (ahead < LEAD) {
        uint32_t n = LEAD - ahead;
        if (n > CHUNK) n = CHUNK;
        mix_chunk(wpos, n);
        wpos = (wpos + n) % RING;
        ahead += n;
    }
}

/* ---- doomgeneric の効果音 (sound_module_t) ---- */
int use_libsamplerate = 0;        /* i_sound.c が設定ファイルに結びつける (使わない) */
float libsamplerate_scale = 0.65f;

static boolean use_prefix;

static boolean snd_init(boolean use_sfx_prefix)
{
    uint32_t w0 = ((uint32_t)ring - 0x20000000u) / 4u;
    use_prefix = use_sfx_prefix;
    memset(ring, 0, sizeof(ring));
    memset(ch, 0, sizeof(ch));
    AUD_PCTL = 0;
    AUD_PSTA = w0;
    AUD_PEND = w0 + RING / 2;
    AUD_PCTL = 0x0Bu;             /* play loop bit16、8kHz */
    wpos = last_play = play_pos();
    running = 1;
    return true;
}

static void snd_shutdown(void)
{
    running = 0;
    AUD_PCTL = 0;
}

static int snd_lumpnum(sfxinfo_t *sfx)
{
    char name[16];
    if (sfx->link)
        sfx = sfx->link;
    if (use_prefix) {
        name[0] = 'd'; name[1] = 's';
        strncpy(name + 2, sfx->name, 9);
    } else
        strncpy(name, sfx->name, 9);
    name[11] = 0;
    return W_CheckNumForName(name);
}

/* DMX 形式 (0x0003、レート、長さ、前後 16 バイトの詰め物) → 8kHz の signed 8bit (直線で補間) */
static struct sfx *convert(sfxinfo_t *sfx)
{
    const byte *d;
    uint32_t lumplen, rate, len, n, i;
    struct sfx *s;
    if (sfx->lumpnum <= 0)
        return NULL;
    lumplen = W_LumpLength(sfx->lumpnum);
    d = W_CacheLumpNum(sfx->lumpnum, PU_STATIC);
    if (lumplen < 8 || d[0] != 3 || d[1] != 0)
        return NULL;
    rate = d[2] | (d[3] << 8);
    len = d[4] | (d[5] << 8) | (d[6] << 16) | ((uint32_t)d[7] << 24);
    if (len > lumplen - 8 || len <= 48 || rate == 0)
        return NULL;
    d += 8 + 16;                  /* DMX は前後 16 バイトを飛ばす */
    len -= 32;
    n = (uint32_t)((uint64_t)len * RATE / rate);
    if (n == 0)
        return NULL;
    s = malloc(sizeof(*s) + n);
    if (!s)
        return NULL;
    for (i = 0; i < n; i++) {
        uint32_t f = (uint32_t)((uint64_t)i * rate * 256u / RATE);   /* 元の位置 (8bit の小数) */
        uint32_t j = f >> 8, t = f & 255u;
        int a = d[j] - 128, b = (j + 1 < len ? d[j + 1] : d[j]) - 128;
        s->data[i] = (int8_t)(a + ((b - a) * (int)t >> 8));
    }
    s->len = n;
    return s;
}

/* 返す番号 (handle) は チャンネル + 1 (0 = 鳴らしていない、上の頭のコメント) */
static int snd_start(sfxinfo_t *sfx, int channel, int vol, int sep)
{
    struct sfx *s;
    (void)sep;
    if (channel < 0 || channel >= NCH)
        return 0;
    if (!sfx->driver_data)
        sfx->driver_data = convert(sfx);
    s = sfx->driver_data;
    ch[channel].s = NULL;         /* 割り込みが途中の値を見ないように、止めてから書き換えて最後に始める */
    if (!s)
        return 0;
    ch[channel].pos = 0;
    ch[channel].vol = vol;
    ch[channel].s = s;
    return channel + 1;
}

static void snd_stop(int handle)
{
    int c = handle - 1;
    if (c >= 0 && c < NCH)
        ch[c].s = NULL;
}

static boolean snd_playing(int handle)
{
    int c = handle - 1;
    return c >= 0 && c < NCH && ch[c].s != NULL;
}

static void snd_params(int handle, int vol, int sep)
{
    int c = handle - 1;
    (void)sep;
    if (c >= 0 && c < NCH)
        ch[c].vol = vol;
}

static void snd_update(void) { }
static void snd_cache(sfxinfo_t *sounds, int num)
{
    int i;
    for (i = 0; i < num; i++) {
        if (sounds[i].lumpnum <= 0)       /* Heretic は 0 = まだ (DOOM は -1) */
            sounds[i].lumpnum = snd_lumpnum(&sounds[i]);
        if (!sounds[i].driver_data)
            sounds[i].driver_data = convert(&sounds[i]);
    }
}

static snddevice_t snd_devices[] = { SNDDEVICE_SB, SNDDEVICE_PAS, SNDDEVICE_GUS, SNDDEVICE_WAVEBLASTER,
                                     SNDDEVICE_SOUNDCANVAS, SNDDEVICE_AWE32 };

sound_module_t DG_sound_module = {
    snd_devices, sizeof(snd_devices) / sizeof(snd_devices[0]),
    snd_init, snd_shutdown, snd_lumpnum, snd_update, snd_params, snd_start, snd_stop, snd_playing, snd_cache,
};
