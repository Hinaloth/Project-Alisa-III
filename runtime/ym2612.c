/*
 * ym2612.c - the FM sound chip (see ym2612.h).
 *
 * Units follow the chip: an operator's phase is a 20-bit counter whose top
 * 10 bits index a sine table; attenuation is 10 bits of 0.09375 dB (the
 * envelope), plus 8 per step of total level; operator outputs are 14-bit
 * signed. A modulating operator's output, halved, is added to the phase
 * index of the one it modulates.
 */
#include "ym2612.h"

#include <math.h>
#include <stdbool.h>
#include <string.h>

#ifndef M_PI
#define M_PI 3.14159265358979323846
#endif

enum { EG_ATTACK, EG_DECAY, EG_SUSTAIN, EG_RELEASE, EG_OFF };

typedef struct {
    uint8_t dt, mul, tl, ks, ar, am, d1r, d2r, sl, rr;
    uint32_t phase;
    int vol;          /* 0 (loudest) .. 1023 (silent) */
    int state;
    bool key;
} Op;

typedef struct {
    Op op[4];          /* S1, S2, S3, S4 */
    uint16_t fnum;
    uint8_t block, latch;
    uint8_t fb, alg, ams, pms;
    bool left, right;
    int32_t fb_out[2];
} Channel;

static struct {
    Channel ch[6];
    uint8_t addr[2];
    /* channel 3 special mode: frequencies of S1, S2, S3 */
    uint16_t ch3_fnum[3];
    uint8_t ch3_block[3], ch3_latch;
    uint8_t mode27;
    /* timers */
    uint16_t ta_value;
    uint8_t tb_value;
    int ta_count, tb_count, tb_sub;
    uint8_t status;
    /* LFO */
    bool lfo_on;
    uint8_t lfo_freq;
    int lfo_count, lfo_step;
    /* DAC */
    uint8_t dac;
    bool dac_on;
    /* envelope clock */
    int eg_timer;
    uint32_t eg_cnt;
} g;

static int g_gain[6] = { 256, 256, 256, 256, 256, 256 };   /* not reset: a PC setting */

void ym2612_set_gain(int channel, int gain)
{
    if (channel >= 0 && channel < 6)
        g_gain[channel] = gain;
}

static int16_t g_sin[1024];
static int32_t g_amp[1024];   /* 2^(-n/64), Q15 */
static bool g_tables;

static const uint8_t k_slot_op[4] = { 0, 2, 1, 3 };   /* register order S1 S3 S2 S4 */
static const uint8_t k_fktable[16] = { 0, 0, 0, 0, 0, 0, 0, 1, 2, 3, 3, 3, 3, 3, 3, 3 };
static const uint8_t k_dt[4 * 32] = {
    0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0,
    0, 0, 0, 0, 1, 1, 1, 1, 1, 1, 1, 1, 2, 2, 2, 2, 2, 3, 3, 3, 4, 4, 4, 5, 5, 6, 6, 7, 8, 8, 8, 8,
    1, 1, 1, 1, 2, 2, 2, 2, 2, 3, 3, 3, 4, 4, 4, 5, 5, 6, 6, 7, 8, 8, 9, 10, 11, 12, 13, 14, 16, 16, 16, 16,
    2, 2, 2, 2, 2, 3, 3, 3, 4, 4, 4, 5, 5, 6, 6, 7, 8, 8, 9, 10, 11, 12, 13, 14, 16, 17, 19, 20, 22, 22, 22, 22,
};
static const uint8_t k_eg_inc[19 * 8] = {
    0, 1, 0, 1, 0, 1, 0, 1,   0, 1, 0, 1, 1, 1, 0, 1,   0, 1, 1, 1, 0, 1, 1, 1,   0, 1, 1, 1, 1, 1, 1, 1,
    1, 1, 1, 1, 1, 1, 1, 1,   1, 1, 1, 2, 1, 1, 1, 2,   1, 2, 1, 2, 1, 2, 1, 2,   1, 2, 2, 2, 1, 2, 2, 2,
    2, 2, 2, 2, 2, 2, 2, 2,   2, 2, 2, 4, 2, 2, 2, 4,   2, 4, 2, 4, 2, 4, 2, 4,   2, 4, 4, 4, 2, 4, 4, 4,
    4, 4, 4, 4, 4, 4, 4, 4,   4, 4, 4, 8, 4, 4, 4, 8,   4, 8, 4, 8, 4, 8, 4, 8,   4, 8, 8, 8, 4, 8, 8, 8,
    8, 8, 8, 8, 8, 8, 8, 8,   16, 16, 16, 16, 16, 16, 16, 16,   0, 0, 0, 0, 0, 0, 0, 0,
};
static const int k_lfo_period[8] = { 108, 77, 71, 67, 62, 44, 8, 5 };
static const int k_ams_shift[4] = { 8, 3, 1, 0 };
static const double k_pms_cents[8] = { 0, 3.4, 6.7, 10, 14, 20, 40, 80 };

static void init_tables(void)
{
    for (int i = 0; i < 1024; i++)
        g_sin[i] = (int16_t)lrint(sin((i + 0.5) * 2.0 * M_PI / 1024.0) * 8191.0);
    for (int i = 0; i < 1024; i++)
        g_amp[i] = (int32_t)lrint(pow(2.0, -i / 64.0) * 32768.0);
    g_tables = true;
}

void ym2612_reset(void)
{
    if (!g_tables)
        init_tables();
    memset(&g, 0, sizeof g);
    for (int c = 0; c < 6; c++) {
        g.ch[c].left = g.ch[c].right = true;
        for (int o = 0; o < 4; o++) {
            g.ch[c].op[o].vol = 1023;
            g.ch[c].op[o].state = EG_OFF;
        }
    }
    g.ta_count = 1024;
    g.tb_count = 256 * 16;
}

uint8_t ym2612_read_status(void) { return g.status; }   /* never busy */

/* ---- registers ------------------------------------------------------------- */

static void key_on(Op *o, bool on)
{
    if (on && !o->key) {
        o->phase = 0;
        o->state = EG_ATTACK;
        if (o->ar >= 31)   /* rates 62-63: no attack at all */
            o->vol = 0, o->state = EG_DECAY;
    } else if (!on && o->key) {
        o->state = EG_RELEASE;
    }
    o->key = on;
}

static void write_timer_mode(uint8_t v)
{
    if ((v & 1) && !(g.mode27 & 1))
        g.ta_count = 1024 - g.ta_value;
    if ((v & 2) && !(g.mode27 & 2))
        g.tb_count = 256 - g.tb_value, g.tb_sub = 0;
    if (v & 0x10) g.status &= (uint8_t)~1;
    if (v & 0x20) g.status &= (uint8_t)~2;
    g.mode27 = v;
}

static void write_reg(int part, uint8_t r, uint8_t v)
{
    if (part == 0 && r < 0x30) {
        switch (r) {
        case 0x22: g.lfo_on = (v & 8) != 0; g.lfo_freq = v & 7; if (!g.lfo_on) g.lfo_step = 0; break;
        case 0x24: g.ta_value = (uint16_t)((g.ta_value & 3) | (v << 2)); break;
        case 0x25: g.ta_value = (uint16_t)((g.ta_value & 0x3FC) | (v & 3)); break;
        case 0x26: g.tb_value = v; break;
        case 0x27: write_timer_mode(v); break;
        case 0x28: {
            int c = v & 3;
            if (c == 3)
                break;
            if (v & 4)
                c += 3;
            for (int s = 0; s < 4; s++)
                key_on(&g.ch[c].op[s], (v >> (4 + s)) & 1);
            break;
        }
        case 0x2A: g.dac = v; break;
        case 0x2B: g.dac_on = (v & 0x80) != 0; break;
        default: break;
        }
        return;
    }
    int c = r & 3;
    if (c == 3 || r < 0x30)
        return;
    Channel *ch = &g.ch[c + part * 3];
    if (r < 0xA0) {
        Op *o = &ch->op[k_slot_op[(r >> 2) & 3]];
        switch (r & 0xF0) {
        case 0x30: o->dt = (v >> 4) & 7; o->mul = v & 15; break;
        case 0x40: o->tl = v & 0x7F; break;
        case 0x50: o->ks = v >> 6; o->ar = v & 31; break;
        case 0x60: o->am = v >> 7; o->d1r = v & 31; break;
        case 0x70: o->d2r = v & 31; break;
        case 0x80: o->sl = v >> 4; o->rr = v & 15; break;
        default: break;   /* $90: SSG-EG */
        }
        return;
    }
    switch (r & 0xFC) {
    case 0xA0: ch->fnum = (uint16_t)(((ch->latch & 7) << 8) | v); ch->block = (ch->latch >> 3) & 7; break;
    case 0xA4: ch->latch = v & 0x3F; break;
    case 0xA8:
        if (part == 0) {   /* channel 3 special: A9 S1, AA S2, A8 S3 */
            static const int k_ch3[3] = { 2, 0, 1 };
            int i = k_ch3[c];
            g.ch3_fnum[i] = (uint16_t)(((g.ch3_latch & 7) << 8) | v);
            g.ch3_block[i] = (g.ch3_latch >> 3) & 7;
        }
        break;
    case 0xAC: if (part == 0) g.ch3_latch = v & 0x3F; break;
    case 0xB0: ch->fb = (v >> 3) & 7; ch->alg = v & 7; break;
    case 0xB4: ch->left = (v & 0x80) != 0; ch->right = (v & 0x40) != 0; ch->ams = (v >> 4) & 3; ch->pms = v & 7; break;
    default: break;
    }
}

void ym2612_write(int port, uint8_t v)
{
    int part = (port >> 1) & 1;
    if (port & 1)
        write_reg(part, g.addr[part], v);
    else
        g.addr[part] = v;
}

/* ---- one sample ---------------------------------------------------------------- */

static void run_timers(void)
{
    if (g.mode27 & 1) {
        if (--g.ta_count <= 0) {
            if (g.mode27 & 4)
                g.status |= 1;
            g.ta_count = 1024 - g.ta_value;
        }
    }
    if (g.mode27 & 2) {
        if (++g.tb_sub >= 16) {
            g.tb_sub = 0;
            if (--g.tb_count <= 0) {
                if (g.mode27 & 8)
                    g.status |= 2;
                g.tb_count = 256 - g.tb_value;
            }
        }
    }
}

static void eg_step(Op *o, int kc)
{
    int ks = kc >> (3 - o->ks);
    int rate;
    switch (o->state) {
    case EG_ATTACK:  rate = o->ar ? 2 * o->ar + ks : 0; break;
    case EG_DECAY:   rate = o->d1r ? 2 * o->d1r + ks : 0; break;
    case EG_SUSTAIN: rate = o->d2r ? 2 * o->d2r + ks : 0; break;
    case EG_RELEASE: rate = 4 * o->rr + 2 + ks; break;
    default: return;
    }
    if (rate == 0)
        return;
    if (rate > 63)
        rate = 63;
    if (o->state == EG_ATTACK && rate >= 62) {
        o->vol = 0;
        o->state = EG_DECAY;
        return;
    }
    int shift = rate < 48 ? 11 - rate / 4 : 0;
    int sel = rate < 48 ? (rate & 3) : rate < 60 ? 4 + (rate - 48) : 16;
    if (g.eg_cnt & ((1u << shift) - 1))
        return;
    int inc = k_eg_inc[sel * 8 + ((g.eg_cnt >> shift) & 7)];
    int sl = o->sl == 15 ? 1023 : o->sl * 32;
    switch (o->state) {
    case EG_ATTACK:
        o->vol += (~o->vol * inc) >> 4;
        if (o->vol <= 0) {
            o->vol = 0;
            o->state = EG_DECAY;
        }
        break;
    case EG_DECAY:
        o->vol += inc;
        if (o->vol >= sl)
            o->state = EG_SUSTAIN;
        break;
    case EG_SUSTAIN:
        o->vol += inc;
        if (o->vol > 1023) o->vol = 1023;
        break;
    default:
        o->vol += inc;
        if (o->vol >= 1023) {
            o->vol = 1023;
            o->state = EG_OFF;
        }
        break;
    }
}

static int lfo_am(void)
{
    if (!g.lfo_on)
        return 0;
    int s = g.lfo_step;
    return s < 64 ? (63 - s) * 2 : (s - 64) * 2;   /* triangle 0..126 */
}

static double lfo_pm(void)
{
    if (!g.lfo_on)
        return 0.0;
    int s = g.lfo_step;   /* triangle -1..1 */
    return s < 32 ? s / 32.0 : s < 96 ? (64 - s) / 32.0 : (s - 128) / 32.0;
}

/* Phase step of one operator for frequency (fnum, block). */
static uint32_t phase_inc(const Op *o, uint32_t fnum, int block, int kc)
{
    uint32_t fc = (fnum << block) >> 1;
    int d = k_dt[(o->dt & 3) * 32 + kc];
    fc = (o->dt & 4) ? fc - (uint32_t)d : fc + (uint32_t)d;
    fc &= 0x1FFFF;
    return o->mul ? fc * o->mul : fc >> 1;
}

static int32_t op_out(Op *o, int32_t mod, int am)
{
    int total = o->vol + (o->tl << 3) + (o->am ? am : 0);
    if (total >= 1024)
        return 0;
    int idx = (int)((o->phase >> 10) + (uint32_t)(mod >> 1)) & 1023;
    return (g_sin[idx] * g_amp[total]) >> 15;
}

static int32_t channel_out(int c, bool eg_tick)
{
    Channel *ch = &g.ch[c];
    int am = lfo_am() >> k_ams_shift[ch->ams];
    double pm = ch->pms ? lfo_pm() * (pow(2.0, k_pms_cents[ch->pms] / 1200.0) - 1.0) : 0.0;
    bool special = c == 2 && (g.mode27 & 0xC0);
    for (int s = 0; s < 4; s++) {
        Op *o = &ch->op[s];
        uint32_t fnum = special && s < 3 ? g.ch3_fnum[s] : ch->fnum;
        int block = special && s < 3 ? g.ch3_block[s] : ch->block;
        int kc = (block << 2) | k_fktable[fnum >> 7];
        if (pm != 0.0)
            fnum = (uint32_t)(fnum + fnum * pm) & 0x7FF;
        o->phase = (o->phase + phase_inc(o, fnum, block, kc)) & 0xFFFFF;
        if (eg_tick)
            eg_step(o, kc);
    }
    Op *op = ch->op;
    int32_t fb = ch->fb ? (ch->fb_out[0] + ch->fb_out[1]) >> (10 - ch->fb) : 0;
    int32_t o1 = op_out(&op[0], fb * 2, am);   /* op_out halves its input */
    ch->fb_out[0] = ch->fb_out[1];
    ch->fb_out[1] = o1;
    int32_t o2, o3, o4, out;
    switch (ch->alg) {
    case 0: o2 = op_out(&op[1], o1, am); o3 = op_out(&op[2], o2, am); out = op_out(&op[3], o3, am); break;
    case 1: o2 = op_out(&op[1], 0, am); o3 = op_out(&op[2], o1 + o2, am); out = op_out(&op[3], o3, am); break;
    case 2: o2 = op_out(&op[1], 0, am); o3 = op_out(&op[2], o2, am); out = op_out(&op[3], o1 + o3, am); break;
    case 3: o2 = op_out(&op[1], o1, am); o3 = op_out(&op[2], 0, am); out = op_out(&op[3], o2 + o3, am); break;
    case 4: o2 = op_out(&op[1], o1, am); o3 = op_out(&op[2], 0, am); o4 = op_out(&op[3], o3, am); out = o2 + o4; break;
    case 5: o2 = op_out(&op[1], o1, am); o3 = op_out(&op[2], o1, am); o4 = op_out(&op[3], o1, am); out = o2 + o3 + o4; break;
    case 6: o2 = op_out(&op[1], o1, am); o3 = op_out(&op[2], 0, am); o4 = op_out(&op[3], 0, am); out = o2 + o3 + o4; break;
    default: o2 = op_out(&op[1], 0, am); o3 = op_out(&op[2], 0, am); o4 = op_out(&op[3], 0, am); out = o1 + o2 + o3 + o4; break;
    }
    if (out > 8191) out = 8191;
    if (out < -8192) out = -8192;
    return out;
}

void ym2612_sample(int32_t *left, int32_t *right)
{
    run_timers();
    if (g.lfo_on && ++g.lfo_count >= k_lfo_period[g.lfo_freq]) {
        g.lfo_count = 0;
        g.lfo_step = (g.lfo_step + 1) & 127;
    }
    bool eg_tick = false;
    if (++g.eg_timer >= 3) {
        g.eg_timer = 0;
        g.eg_cnt++;
        eg_tick = true;
    }
    int32_t l = 0, r = 0;
    for (int c = 0; c < 6; c++) {
        int32_t v = channel_out(c, eg_tick);
        if (c == 5 && g.dac_on)
            v = ((int32_t)g.dac - 128) << 6;
        v = v * g_gain[c] / 256;
        if (g.ch[c].left) l += v;
        if (g.ch[c].right) r += v;
    }
    *left = l;
    *right = r;
}
