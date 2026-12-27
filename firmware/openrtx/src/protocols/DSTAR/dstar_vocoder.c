/*
 * SPDX-FileCopyrightText: Copyright 2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 *
 * Clean-room fixed-point AMBE-2400 vocoder for OpenRTX DM-32UV.
 * Uses ISC-licensed standard AMBE-2400 codebook tables (dstar_ambe_tables.h)
 * for bit-exact interoperability with hardware AMBE-2000/2020/3000 radios.
 */
#include "dstar_vocoder.h"
#include "dstar_ambe_tables.h"
#include "dstar_enc_tables.h"
#include "dstar_pitch_tables.h"
#include <limits.h>
#include <stdlib.h>
#include <string.h>

#define Q11            2048
#define VOICE_GAIN_Q11 5751   /* log2(7) in Q11 */
/* D-STAR radios use DVSI's chip, whose rules differ from mbelib's in the pitch,
 * the number of harmonics, the prediction and the gain. The numbers are the ones
 * VA3BPF measured on an IC-705 (OpenDMR issue 760); no OpenDMR code is used. */
#define PREDICT_Q15    26214  /* 0.80 in Q15: share of the last frame's spectrum */

#define DEC_NOISE_Q11  25600 /* level of the shaped noise, see dec_noise() */

/* Encoder analysis */
#define ENC_FIT_BINS   128    /* pitch refinement looks at harmonics up to 2 kHz */
#define ENC_KEEP24     24     /* codewords kept for the joint block-mean search */
#define ENC_KEEP58     12
#define ENC_VOICED_Q11   (-17932) /* log2(2 / sum(window)), amplitude in Q3 */
#define ENC_UNVOICED_Q11 (-27193) /* log2(0.65 * 2 / sqrt(512 * sum(window^2))), width in Q12 */
#define ENC_LEVEL_Q11  1024    /* +3 dB: level sent for the same microphone level */

/* Standard AMBE-2400 bit packing map for fields b[0..8] across 49 payload bits */
static const uint8_t ambe_pos[9][9] = {
    {  0,  1,  2,  3,  4,  5, 48 },
    { 38, 39, 40, 41 },
    {  6,  7,  8,  9, 42, 43 },
    { 10, 11, 12, 13, 14, 15, 16, 44, 45 },
    { 17, 18, 19, 20, 21, 46, 47 },
    { 22, 23, 25, 26 },
    { 27, 28, 29, 30 },
    { 31, 32, 33, 34 },
    { 35, 36, 37 },
};
static const uint8_t ambe_width[9] = { 7, 4, 6, 9, 7, 4, 4, 4, 3 };
static const int16_t (*const hoc_tbl[4])[4] = { hoc0, hoc1, hoc2, hoc3 };

/* Quarter-wave sine table (65 entries: 0..pi/2 in Q15) for fast trig */
static const int16_t sin_q15[65] = {
        0,   804,  1608,  2410,  3212,  4011,  4808,  5602,
     6393,  7179,  7962,  8739,  9512, 10278, 11039, 11793,
    12539, 13279, 14010, 14732, 15446, 16151, 16846, 17530,
    18204, 18868, 19519, 20159, 20787, 21403, 22005, 22594,
    23170, 23731, 24279, 24811, 25329, 25832, 26319, 26790,
    27245, 27683, 28105, 28510, 28898, 29268, 29621, 29956,
    30273, 30571, 30852, 31113, 31356, 31580, 31785, 31971,
    32137, 32285, 32412, 32521, 32609, 32678, 32728, 32757,
    32767
};

/* 2^x table for x in [0, 1] in 32 steps, Q14 (16384..32768) */
static const uint16_t exp2_q14[33] = {
    16384, 16743, 17109, 17484, 17867, 18258, 18658, 19067,
    19484, 19911, 20347, 20793, 21248, 21714, 22190, 22676,
    23170, 23681, 24200, 24730, 25271, 25825, 26391, 26969,
    27560, 28164, 28781, 29412, 30056, 30715, 31388, 32076,
    32768
};

/* log2(1 + i/32) in Q11 (0..2048) */
static const uint16_t log2_q11[33] = {
       0,   91,  179,  265,  348,  429,  509,  586,
     661,  735,  807,  877,  945, 1012, 1078, 1142,
    1205, 1266, 1326, 1385, 1443, 1500, 1555, 1610,
    1663, 1716, 1767, 1818, 1867, 1916, 1964, 2011,
    2048
};

/* 15-tap 1.1 kHz LPF for pitch extraction */
static const int16_t pitch_lpf[15] = {
    66, -83, -515, -803, 433, 3962, 8232, 10184, 8232, 3962, 433, -803, -515, -83, 66
};

static inline int16_t sat16(int32_t x)
{
    if (x > 32767) return 32767;
    if (x < -32768) return -32768;
    return (int16_t)x;
}

static inline int32_t clamp32(int32_t x, int32_t lo, int32_t hi)
{
    if (x < lo) return lo;
    if (x > hi) return hi;
    return x;
}

static inline int32_t mul_q15(int32_t a, int16_t b)
{
    return (int32_t)(((int64_t)a * (int64_t)b) >> 15);
}

/* Sine from 8-bit angle index (0..255 = 0..2*pi), Q15 */
static inline int16_t sin_idx256(uint32_t idx)
{
    idx &= 255u;
    if (idx <= 64u)  return sin_q15[idx];
    if (idx <= 128u) return sin_q15[128u - idx];
    if (idx <= 192u) return (int16_t)(-sin_q15[idx - 128u]);
    return (int16_t)(-sin_q15[256u - idx]);
}

/* Interpolated cosine from 32-bit phase (0..2^32 = 0..2*pi), Q15 */
static int16_t cos_q32(uint32_t ph)
{
    uint32_t idx = (ph >> 24) + 64u;
    uint32_t frac = (ph >> 16) & 255u;
    int32_t c0 = sin_idx256(idx);
    int32_t c1 = sin_idx256(idx + 1u);
    return (int16_t)(c0 + (((c1 - c0) * (int32_t)frac) >> 8));
}

static int32_t fast_log2_q11(uint32_t x)
{
    if (x == 0u)
        return -(32 * Q11);
    int e = 31 - __builtin_clz(x);
    uint32_t norm = (e >= 16) ? (x >> (e - 16)) : (x << (16 - e)); /* [65536, 131072) */
    uint32_t frac = norm & 0xFFFFu;
    uint32_t i = frac >> 11; /* 0..31 */
    uint32_t f = frac & 0x7FFu;
    int32_t l0 = log2_q11[i];
    int32_t l1 = log2_q11[i + 1u];
    return (e << 11) + l0 + (((l1 - l0) * (int32_t)f) >> 11);
}

static int32_t fast_exp2_q11(int32_t x)
{
    if (x < -12 * Q11) return 0;
    if (x > 20 * Q11)  return 1 << 20;
    int32_t ip = x >> 11;
    uint32_t fr = (uint32_t)(x & 2047);
    uint32_t i = fr >> 6; /* 0..31 */
    uint32_t f = fr & 63u;
    int32_t m = exp2_q14[i] + (((int32_t)(exp2_q14[i + 1u] - exp2_q14[i]) * (int32_t)f) >> 6);
    if (ip >= 14)
        return m << (ip - 14);
    if (ip >= 0)
        return m >> (14 - ip);
    int shift = 14 - ip;
    return (shift >= 30) ? 0 : (m >> shift);
}

/* --- AMBE-2400 parameter packing / unpacking & DCT helpers --- */
static void unpack_fields(const uint8_t bits[DSTAR_AMBE_BITS], uint16_t b[9])
{
    for (unsigned i = 0; i < 9u; ++i) {
        uint16_t v = 0u;
        for (unsigned j = 0; j < ambe_width[i]; ++j)
            v = (uint16_t)((v << 1) | (bits[ambe_pos[i][j]] & 1u));
        b[i] = v;
    }
    b[8] <<= 1; /* LSB of hoc3 index is not transmitted */
}

static void pack_fields(uint16_t b[9], uint8_t bits[DSTAR_AMBE_BITS])
{
    memset(bits, 0, DSTAR_AMBE_BITS);
    b[8] >>= 1;
    for (unsigned i = 0; i < 9u; ++i) {
        for (unsigned j = 0; j < ambe_width[i]; ++j)
            bits[ambe_pos[i][j]] = (uint8_t)((b[i] >> (ambe_width[i] - 1u - j)) & 1u);
    }
}

static inline unsigned harm_band(uint32_t w0Val, unsigned l)
{
    unsigned idx = (unsigned)(((w0Val >> 12) * (l + 1u)) >> 16);
    return (idx < 8u) ? idx : 7u;
}

static int32_t dct_inverse(const int32_t *c, unsigned count, unsigned at, unsigned n)
{
    int32_t sum = c[0];
    uint32_t step = (UINT32_C(0x40000000) / n) * (2u * at + 1u);
    uint32_t ph = step;
    for (unsigned k = 1; k < count; ++k, ph += step)
        sum += mul_q15(2 * c[k], cos_q32(ph));
    return sum;
}

static void predict_logm(const int16_t *prevLogm, uint8_t prevL, unsigned n, int32_t *out)
{
    int32_t sum = 0;
    unsigned rem = 0u, old = 0u;
    for (unsigned i = 0; i < n; ++i) {
        rem += prevL;
        while (rem >= n) {
            rem -= n;
            old++;
        }
        if (prevL == 0u) {
            out[i] = 0;
        } else {
            int32_t p = prevLogm[old == 0u ? 0u : old - 1u];
            int32_t q = prevLogm[old >= prevL ? prevL - 1u : old];
            out[i] = ((p + (q - p) * (int32_t)rem / (int32_t)n) * PREDICT_Q15) >> 15;
        }
        sum += out[i];
    }
    int32_t avg = sum / (int32_t)n;
    for (unsigned i = 0; i < n; ++i)
        out[i] -= avg;
}

static void prba_expand(const uint16_t b[9], int32_t out[8])
{
    int32_t g[8] = { 0 };
    for (unsigned i = 0; i < 3u; ++i)
        g[i + 1u] = prba24[b[3]][i];
    for (unsigned i = 0; i < 4u; ++i)
        g[i + 4u] = prba58[b[4]][i];
    for (unsigned i = 0; i < 8u; ++i)
        out[i] = dct_inverse(g, 8u, i, 8u);
}

/* Spectral shape b[3..8] describe on top of the prediction, as the decoder
 * builds it. Returns the sum of its values. */
static int32_t rebuild_shape(const int16_t *prevLogm, uint8_t prevL, unsigned L,
                             const uint16_t b[9], int32_t shape[DSTAR_MAX_HARM])
{
    int32_t low[8], coeff[6];
    predict_logm(prevLogm, prevL, L, shape);
    prba_expand(b, low);

    int32_t avg = 0;
    unsigned at = 0u;
    for (unsigned blk = 0; blk < 4u; ++blk) {
        unsigned cnt = blocks[L][blk];
        unsigned need = (cnt < 6u) ? cnt : 6u;
        unsigned pair = blk * 2u;
        coeff[0] = (low[pair] + low[pair + 1u]) >> 1;
        coeff[1] = mul_q15(low[pair] - low[pair + 1u], 11585);
        for (unsigned k = 2u; k < need; ++k)
            coeff[k] = hoc_tbl[blk][b[5u + blk]][k - 2u];
        for (unsigned i = 0; i < cnt; ++i, ++at) {
            shape[at] += dct_inverse(coeff, need, i, cnt);
            avg += shape[at];
        }
    }
    return avg;
}

static unsigned vq_nearest(const int32_t *target, const int16_t *tbl,
                           unsigned entries, unsigned stride, unsigned dims, unsigned step)
{
    uint32_t best = UINT32_MAX;
    unsigned bestIdx = 0u;
    for (unsigned i = 0; i < entries; i += step) {
        uint32_t cost = 0u;
        const int16_t *row = tbl + i * stride;
        for (unsigned j = 0; j < dims; ++j) {
            int32_t d = (target[j] - row[j]) >> 3;
            cost += (uint32_t)(d * d);
        }
        if (cost < best) {
            best = cost;
            bestIdx = i;
        }
    }
    return bestIdx;
}

static unsigned find_pitch_index(uint16_t targetPeriod4)
{
    unsigned lo = 0u, hi = DSTAR_PITCHES - 1u;
    while (lo < hi) {
        unsigned mid = (lo + hi) >> 1;
        if (period4[mid] < targetPeriod4)
            lo = mid + 1u;
        else
            hi = mid;
    }
    if (lo > 0u && (targetPeriod4 - period4[lo - 1u]) <= (period4[lo] - targetPeriod4))
        return lo - 1u;
    return lo;
}

void dstar_vocoder_init(dstar_vocoder_t *v)
{
    memset(v, 0, sizeof(*v));
    v->noiseRng = 0x12345678u;
    v->decGain = 16384;
    for (unsigned l = 0; l < DSTAR_MAX_HARM; ++l) {
        v->noiseRng = v->noiseRng * 1664525u + 1013904223u;
        v->phase[l] = v->noiseRng;
    }
}

/* --- Encoder ---------------------------------------------------------------
 *
 * MBE analysis (Griffin & Lim's multiband excitation model): pitch, voicing
 * and harmonic amplitudes are all measured on the same 201-sample window by a
 * least-squares fit of the window's own spectrum at every harmonic, so the
 * three always describe the same instant of the signal.
 */

static inline int16_t enc_sin(uint32_t i)
{
    i &= 511u;
    if (i <= 128u) return enc_sin512[i];
    if (i <= 256u) return enc_sin512[256u - i];
    if (i <= 384u) return (int16_t)(-enc_sin512[i - 256u]);
    return (int16_t)(-enc_sin512[512u - i]);
}

static inline int32_t mul_r15(int32_t a, int32_t b)
{
    return (a * b + (1 << 14)) >> 15; /* |a| < 2^16 */
}

/* 256-point complex FFT in place with block scaling: every value stays below
 * 2^15. Returns the number of halvings done. */
static int cfft256(int32_t *z)
{
    int shifts = 0;
    for (unsigned i = 1u, j = 0u; i < 256u; ++i) {
        unsigned bit = 128u;
        for (; (j & bit) != 0u; bit >>= 1)
            j ^= bit;
        j |= bit;
        if (i < j) {
            int32_t tr = z[2u * i], ti = z[2u * i + 1u];
            z[2u * i] = z[2u * j];
            z[2u * i + 1u] = z[2u * j + 1u];
            z[2u * j] = tr;
            z[2u * j + 1u] = ti;
        }
    }
    for (unsigned len = 2u; len <= 256u; len <<= 1) {
        uint32_t mag = 0u;
        for (unsigned i = 0u; i < 512u; ++i)
            mag |= (uint32_t)(z[i] < 0 ? -z[i] : z[i]);
        if (mag >= (1u << 13)) { /* a butterfly grows by at most 1 + sqrt(2) */
            int s = (mag >= (1u << 14)) ? 2 : 1;
            for (unsigned i = 0u; i < 512u; ++i)
                z[i] = (z[i] + (1 << (s - 1))) >> s;
            shifts += s;
        }
        unsigned half = len >> 1, step = 512u / len;
        for (unsigned k = 0u; k < half; ++k) {
            int32_t wr = enc_sin(k * step + 128u), wi = -enc_sin(k * step);
            for (unsigned i = k; i < 256u; i += len) {
                int32_t *a = z + 2u * i, *b = z + 2u * (i + half);
                int32_t tr = (b[0] * wr - b[1] * wi + (1 << 14)) >> 15;
                int32_t ti = (b[0] * wi + b[1] * wr + (1 << 14)) >> 15;
                b[0] = a[0] - tr;
                b[1] = a[1] - ti;
                a[0] += tr;
                a[1] += ti;
            }
        }
    }
    return shifts;
}

/* Spectrum of the windowed signal around x[0] (x[-ENC_HW..ENC_HW]): 256 bins of
 * 15.625 Hz as re, im pairs scaled to 12 bits. True value = s * 2^(*ex). */
static void enc_spectrum(const int16_t *x, int32_t *s, int *ex)
{
    int32_t *z = s;
    int32_t peak = 1;
    memset(z, 0, 512u * sizeof(int32_t));
    for (int n = -ENC_HW; n <= ENC_HW; ++n) {
        /* the window's centre at sample 0 of the circular buffer: no linear phase */
        int32_t v = (int32_t)x[n] * enc_window[n < 0 ? -n : n]; /* Q15 */
        z[(unsigned)n & 511u] = v;
        int32_t a = v < 0 ? -v : v;
        if (a > peak) peak = a;
    }
    int down = (31 - __builtin_clz((uint32_t)peak)) - 12; /* to 13 bits */
    for (unsigned i = 0u; i < 512u; ++i)
        z[i] = (down >= 0) ? (z[i] >> down) : (z[i] * (1 << -down));
    int e = down - 15 + cfft256(z);

    /* Split the packed 256-point transform into the real one of 512 points */
    s[0] = z[0] + z[1]; /* bin 0; bin 256 is not used */
    s[1] = 0;
    for (unsigned k = 1u; k <= 128u; ++k) {
        unsigned m = 256u - k;
        int32_t ar = z[2u * k], ai = z[2u * k + 1u], br = z[2u * m], bi = z[2u * m + 1u];
        int32_t er = (ar + br) >> 1, ei = (ai - bi) >> 1;
        int32_t dr = (ai + bi) >> 1, di = (br - ar) >> 1;
        int32_t wr = enc_sin(k + 128u), wi = -enc_sin(k);
        int32_t tr = mul_r15(dr, wr) - mul_r15(di, wi);
        int32_t ti = mul_r15(dr, wi) + mul_r15(di, wr);
        s[2u * k] = er + tr;
        s[2u * k + 1u] = ei + ti;
        s[2u * m] = er - tr;
        s[2u * m + 1u] = ti - ei;
    }
    uint32_t mag = 1u;
    for (unsigned i = 0u; i < 512u; ++i)
        mag |= (uint32_t)(s[i] < 0 ? -s[i] : s[i]);
    int sh = (31 - __builtin_clz(mag)) - 11; /* to 12 bits */
    for (unsigned i = 0u; i < 512u; ++i)
        s[i] = (sh > 0) ? ((s[i] + (1 << (sh - 1))) >> sh) : (s[i] * (1 << -sh));
    *ex = e + sh;
}

typedef struct {
    uint32_t err;    /* energy the harmonic does not explain */
    uint32_t en;     /* energy of its band */
    uint32_t amp2;   /* squared amplitude of the fitted harmonic, Q6 */
    uint16_t bins;
} enc_harm_t;

/* Fit harmonics 1..n of w0Val up to bin maxBin. Returns error / energy in Q15. */
static uint32_t enc_fit(const int32_t *s, uint32_t w0Val, unsigned n,
                        unsigned maxBin, enc_harm_t *out)
{
    uint64_t te = 0u, tn = 0u;
    uint32_t f = (w0Val + 1024u) >> 11; /* bins, Q12 */
    uint32_t c = f;
    int k = (int)((f - (f >> 1) + 4095u) >> 12);
    for (unsigned l = 0u; l < n && (c >> 12) <= maxBin; ++l, c += f) {
        int hi = (int)((c + (f >> 1) + 4095u) >> 12); /* first bin of the next band */
        if (hi > 256) hi = 256;
        int32_t nr = 0, ni = 0;
        uint32_t ww = 1u, en = 0u;
        int first = k;
        for (; k < hi; ++k) {
            int32_t d = (k * 4096) - (int32_t)c;
            uint32_t j = (uint32_t)((d < 0 ? -d : d) + 64) >> 7;
            int32_t w = (j < ENC_RESP_LEN) ? enc_response[j] : 0;
            int32_t re = s[2 * k], im = s[2 * k + 1];
            nr += w * re;
            ni += w * im;
            ww += (uint32_t)(w * w);
            en += (uint32_t)(re * re + im * im);
        }
        int32_t q = (int32_t)(ww >> 12);
        if (q < 1) q = 1;
        int32_t ar = (nr * 8) / q, ai = (ni * 8) / q; /* Q3 */
        uint32_t a2 = (uint32_t)(ar * ar) + (uint32_t)(ai * ai);
        uint32_t pr = (uint32_t)(((uint64_t)a2 * (uint32_t)q) >> 18);
        uint32_t er = (pr < en) ? (en - pr) : 0u;
        te += er;
        tn += en;
        if (out != NULL) {
            out[l].err = er;
            out[l].en = en;
            out[l].amp2 = a2;
            out[l].bins = (uint16_t)(k > first ? k - first : 1);
        }
    }
    return (tn > 0u) ? (uint32_t)((te << 15) / tn) : 32768u;
}

/* Pitch candidates: peaks of the normalised autocorrelation of the low-passed
 * signal around lp[0]. Lag in 1/64 of 8 kHz sample, cost Q15 (0 = periodic). */
static void enc_pitch_candidates(const int16_t *lp, int avail, dstar_pitch_cand_t *o)
{
    int32_t r[ENC_LAG_MAX + 3];
    int32_t peak = 1;
    for (int i = -2 * ENC_CORR_HALF - ENC_LAG_MAX - 1; i < avail; ++i) {
        int32_t a = lp[i] < 0 ? -lp[i] : lp[i];
        if (a > peak) peak = a;
    }
    int sh = (31 - __builtin_clz((uint32_t)peak)) - 11; /* products to 24 bits */
    if (sh < 0) sh = 0;
    for (int lag = ENC_LAG_MIN - 1; lag <= ENC_LAG_MAX + 1; ++lag) {
        int32_t ab = 0, aa = 0, bb = 0;
        for (int n = -ENC_CORR_HALF; n < ENC_CORR_HALF; ++n) {
            int j = 2 * n + lag;
            if (j >= avail)
                break;
            int32_t u = lp[2 * n - lag] >> sh, v = lp[j] >> sh;
            ab += u * v;
            aa += u * u;
            bb += v * v;
        }
        int32_t c = 0;
        if (ab > 0) {
            int32_t d = fast_log2_q11((uint32_t)ab)
                      - ((fast_log2_q11((uint32_t)aa + 1u) + fast_log2_q11((uint32_t)bb + 1u)) >> 1);
            c = fast_exp2_q11(clamp32(d, -12 * Q11, 0) + 15 * Q11);
        }
        r[lag] = c;
    }
    o->n = 0u;
    for (int lag = ENC_LAG_MIN; lag <= ENC_LAG_MAX; ++lag) {
        if (r[lag] <= r[lag - 1] || r[lag] < r[lag + 1] || r[lag] < 8192)
            continue;
        int32_t den = 2 * (r[lag - 1] - 2 * r[lag] + r[lag + 1]);
        int32_t num = r[lag - 1] - r[lag + 1];
        int32_t d64 = (den < 0) ? (num * 64) / den : 0; /* peak offset, 1/64 lag */
        uint16_t per = (uint16_t)(2 * (lag * 64 + d64));
        int32_t val = r[lag] - ((num >> 2) * d64) / 64;
        /* 0.04 per octave towards the short period */
        int32_t bias = ((fast_log2_q11(per) - fast_log2_q11(20u * 64u)) * 1311) >> 11;
        int32_t cost = 32768 - val + bias;
        unsigned at = o->n;
        if (at == DSTAR_PITCH_CANDS) {
            if (cost >= o->cost[--at])
                continue;
        } else {
            o->n++;
        }
        for (; at > 0u && o->cost[at - 1u] > cost; --at) {
            o->cost[at] = o->cost[at - 1u];
            o->period[at] = o->period[at - 1u];
            o->corr[at] = o->corr[at - 1u];
        }
        o->cost[at] = cost;
        o->period[at] = per;
        o->corr[at] = val;
    }
}

/* Choose a candidate by its cost plus the jump from the previous frame's
 * candidates. Returns its index or -1. */
static int enc_track(dstar_vocoder_t *v, dstar_pitch_cand_t *cur)
{
    const dstar_pitch_cand_t *prev = &v->encCand;
    int32_t best = INT32_MAX;
    int idx = -1;
    for (unsigned i = 0u; i < cur->n; ++i) {
        int32_t m = (prev->n > 0u) ? 16384 : 0;
        int32_t lp = fast_log2_q11(cur->period[i]);
        for (unsigned j = 0u; j < prev->n; ++j) {
            int32_t d = lp - fast_log2_q11(prev->period[j]);
            int32_t t = prev->cost[j] + ((d < 0 ? -d : d) * 11); /* |ln ratio|, Q15 */
            if (t < m) m = t;
        }
        cur->cost[i] += (m * 13) >> 5; /* 0.4 */
        if (cur->cost[i] < best) {
            best = cur->cost[i];
            idx = (int)i;
        }
    }
    for (unsigned i = 0u; i < cur->n; ++i)
        cur->cost[i] -= best;
    v->encCand = *cur;
    return idx;
}

/* Refine a period (1/64 sample) to the w0 whose harmonics fit best below 2 kHz */
static uint32_t enc_refine(const int32_t *s, uint32_t period64)
{
    uint32_t base = (uint32_t)((UINT64_C(1) << 38) / period64);
    uint32_t best = UINT32_MAX, w = base;
    for (int i = -6; i <= 6; ++i) { /* +-3 % */
        uint32_t t = base + (uint32_t)((int32_t)(base / 200u) * i);
        uint32_t e = enc_fit(s, t, DSTAR_MAX_HARM, ENC_FIT_BINS, NULL);
        if (e < best) {
            best = e;
            w = t;
        }
    }
    for (uint32_t d = base / 400u; d >= base / 1600u; d >>= 1) {
        uint32_t mid = w;
        for (int i = -1; i <= 1; i += 2) {
            uint32_t t = mid + (uint32_t)((int32_t)d * i);
            uint32_t e = enc_fit(s, t, DSTAR_MAX_HARM, ENC_FIT_BINS, NULL);
            if (e < best) {
                best = e;
                w = t;
            }
        }
    }
    return w;
}

/* Quantize the log2 amplitudes (Q11, decoder model domain) into b[2..8]: the
 * louder harmonics weigh more, the block means are searched jointly. */
static void enc_quantize(dstar_vocoder_t *v, const int32_t *logm, unsigned L,
                         uint32_t w0Val, uint16_t b[9])
{
    int32_t pred[DSTAR_MAX_HARM], r[DSTAR_MAX_HARM], w[DSTAR_MAX_HARM];
    int16_t basis[7][DSTAR_MAX_HARM];
    predict_logm(v->encLogm, v->encL, L, pred);

    int32_t mean = 0, top = INT32_MIN;
    for (unsigned l = 0u; l < L; ++l) {
        mean += logm[l];
        w[l] = logm[l] + (voicing[b[1]][harm_band(w0Val, l)] ? 0 : noise_gain[b[0]]);
        if (w[l] > top) top = w[l];
    }
    mean /= (int32_t)L;
    for (unsigned l = 0u; l < L; ++l) {
        r[l] = logm[l] - mean - pred[l];
        w[l] = fast_exp2_q11(8 * Q11 + ((w[l] - top) >> 1)); /* sqrt(amplitude), Q8 */
        if (w[l] < 8) w[l] = 8;
    }

    /* What each PRBA coefficient adds to every harmonic, Q12, and the plain
     * (unweighted) coefficients u of the residual */
    int32_t u[7] = { 0 };
    unsigned at = 0u;
    for (unsigned q = 0u; q < 4u; ++q) {
        unsigned cnt = blocks[L][q];
        int32_t d0 = 0, d1 = 0;
        uint32_t step = UINT32_C(0x40000000) / cnt, ph = step;
        for (unsigned i = 0u; i < cnt; ++i, ++at, ph += 2u * step) {
            int32_t cs = cos_q32(ph);
            d0 += r[at];
            d1 += mul_q15(r[at], (int16_t)cs);
            for (unsigned k = 0u; k < 7u; ++k) {
                int32_t a = enc_prba_cos[k][2u * q], c = enc_prba_cos[k][2u * q + 1u];
                basis[k][at] = (int16_t)(((a + c) >> 1)
                             + ((((a - c) * 11585) >> 15) * cs >> 14));
            }
        }
        d0 /= (int32_t)cnt;
        d1 = ((d1 / (int32_t)cnt) * 23170) >> 14; /* sqrt(2) */
        for (unsigned k = 0u; k < 7u; ++k)
            u[k] += (d0 + d1) * enc_prba_cos[k][2u * q] + (d0 - d1) * enc_prba_cos[k][2u * q + 1u];
    }
    for (unsigned k = 0u; k < 7u; ++k)
        u[k] >>= 16;

    /* Weighted normal equations: cost(z) = z' G z - 2 z' y */
    int32_t G[7][7], y[7];
    for (unsigned a = 0u; a < 7u; ++a) {
        int64_t sy = 0;
        int32_t wb[DSTAR_MAX_HARM];
        for (unsigned l = 0u; l < L; ++l) {
            wb[l] = w[l] * basis[a][l]; /* Q20 */
            sy += (int64_t)wb[l] * r[l];
        }
        y[a] = (int32_t)(sy >> 12);
        for (unsigned c = a; c < 7u; ++c) {
            int64_t sg = 0;
            for (unsigned l = 0u; l < L; ++l)
                sg += (int64_t)wb[l] * basis[c][l];
            G[a][c] = G[c][a] = (int32_t)(sg >> 24);
        }
    }

    /* Best few codewords of each book with the other at its plain value */
    uint16_t i1[ENC_KEEP24], i2[ENC_KEEP58];
    int64_t c1[ENC_KEEP24], c2[ENC_KEEP58];
    int32_t y1[3], y2[4];
    for (unsigned a = 0u; a < 3u; ++a) {
        int64_t t = y[a];
        for (unsigned d = 3u; d < 7u; ++d)
            t -= (int64_t)G[a][d] * u[d];
        y1[a] = 2 * (int32_t)t;
    }
    for (unsigned a = 0u; a < 4u; ++a) {
        int64_t t = y[3u + a];
        for (unsigned d = 0u; d < 3u; ++d)
            t -= (int64_t)G[3u + a][d] * u[d];
        y2[a] = 2 * (int32_t)t;
    }
    for (unsigned i = 0u; i < ENC_KEEP24; ++i)
        c1[i] = INT64_MAX;
    for (unsigned i = 0u; i < ENC_KEEP58; ++i)
        c2[i] = INT64_MAX;
    for (unsigned i = 0u; i < 512u; ++i) {
        int32_t p = prba24[i][0], q = prba24[i][1], s = prba24[i][2];
        int64_t c = (int64_t)p * (G[0][0] * p + 2 * (G[0][1] * q + G[0][2] * s) - y1[0])
                  + (int64_t)q * (G[1][1] * q + 2 * G[1][2] * s - y1[1])
                  + (int64_t)s * (G[2][2] * s - y1[2]);
        unsigned k = ENC_KEEP24;
        for (; k > 0u && c < c1[k - 1u]; --k) {
            if (k < ENC_KEEP24) {
                c1[k] = c1[k - 1u];
                i1[k] = i1[k - 1u];
            }
        }
        if (k < ENC_KEEP24) {
            c1[k] = c;
            i1[k] = (uint16_t)i;
        }
    }
    for (unsigned i = 0u; i < 128u; ++i) {
        const int16_t *z = prba58[i];
        int64_t c = 0;
        for (unsigned a = 0u; a < 4u; ++a) {
            int32_t t = G[3u + a][3u + a] * z[a] - y2[a];
            for (unsigned d = a + 1u; d < 4u; ++d)
                t += 2 * G[3u + a][3u + d] * z[d];
            c += (int64_t)z[a] * t;
        }
        unsigned k = ENC_KEEP58;
        for (; k > 0u && c < c2[k - 1u]; --k) {
            if (k < ENC_KEEP58) {
                c2[k] = c2[k - 1u];
                i2[k] = i2[k - 1u];
            }
        }
        if (k < ENC_KEEP58) {
            c2[k] = c;
            i2[k] = (uint16_t)i;
        }
    }
    /* Best pair: c1 and c2 each hold the cross term with the other's plain
     * value; swap those for the real one, 2 z24' G (z58 - u58) - 2 u24' G z58 */
    int64_t best = INT64_MAX;
    for (unsigned i = 0u; i < ENC_KEEP24; ++i) {
        const int16_t *z = prba24[i1[i]];
        int32_t g[4];
        int64_t base = c1[i];
        for (unsigned d = 0u; d < 4u; ++d) {
            g[d] = 2 * (G[0][3u + d] * (z[0] - u[0]) + G[1][3u + d] * (z[1] - u[1])
                      + G[2][3u + d] * (z[2] - u[2]));
            int32_t full = 2 * (G[0][3u + d] * z[0] + G[1][3u + d] * z[1] + G[2][3u + d] * z[2]);
            base -= (int64_t)full * u[3u + d];
        }
        for (unsigned j = 0u; j < ENC_KEEP58; ++j) {
            const int16_t *t = prba58[i2[j]];
            int64_t c = base + c2[j] + (int64_t)g[0] * t[0] + (int64_t)g[1] * t[1]
                      + (int64_t)g[2] * t[2] + (int64_t)g[3] * t[3];
            if (c < best) {
                best = c;
                b[3] = i1[i];
                b[4] = i2[j];
            }
        }
    }

    /* Higher-order coefficients of each block on what is left */
    at = 0u;
    for (unsigned q = 0u; q < 4u; ++q) {
        unsigned cnt = blocks[L][q];
        unsigned need = (cnt < 6u) ? cnt : 6u;
        int32_t cs[4][32];
        uint32_t step = UINT32_C(0x40000000) / cnt;
        for (unsigned i = 0u; i < cnt; ++i) {
            for (unsigned a = 0u; a < 3u; ++a)
                r[at + i] -= ((int32_t)basis[a][at + i] * prba24[b[3]][a]) >> 12;
            for (unsigned a = 0u; a < 4u; ++a)
                r[at + i] -= ((int32_t)basis[3u + a][at + i] * prba58[b[4]][a]) >> 12;
            for (unsigned k = 2u; k < need; ++k)
                cs[k - 2u][i] = cos_q32(step * k * (2u * i + 1u)) >> 2; /* 2 cos, Q12 */
        }
        int64_t low = INT64_MAX;
        for (unsigned i = 0u; i < 16u; i += (q == 3u) ? 2u : 1u) {
            int64_t c = 0;
            for (unsigned j = 0u; j < cnt; ++j) {
                int32_t t = 0;
                for (unsigned k = 2u; k < need; ++k)
                    t += cs[k - 2u][j] * hoc_tbl[q][i][k - 2u];
                t = clamp32(r[at + j] - (t >> 12), -32767, 32767);
                c += (int64_t)(t * t) * w[at + j];
            }
            if (c < low) {
                low = c;
                b[5u + q] = (uint16_t)i;
            }
        }
        at += cnt;
    }

    /* Gain last, against the shape the decoder will really build */
    int32_t shape[DSTAR_MAX_HARM];
    int32_t avg = rebuild_shape(v->encLogm, v->encL, L, b, shape) / (int32_t)L;
    int32_t halfLog = fast_log2_q11(L) >> 1;
    int32_t num = 0, den = 0;
    for (unsigned l = 0u; l < L; ++l) {
        num += w[l] * (logm[l] - (shape[l] - avg));
        den += w[l];
    }
    int32_t delta = (num / den + halfLog) >> 1; /* the gain has no memory */
    b[2] = (uint16_t)vq_nearest(&delta, gain, 64u, 1u, 1u, 1u);

    int32_t gamma = 2 * gain[b[2]];
    v->encL = (uint8_t)L;
    for (unsigned l = 0u; l < L; ++l)
        v->encLogm[l] = sat16(shape[l] - avg + gamma - halfLog);
}

void dstar_vocoder_encode(dstar_vocoder_t *v,
                          const int16_t pcm[DSTAR_PCM_FRAME],
                          uint8_t bits[DSTAR_AMBE_BITS])
{
    uint16_t b[9] = { 0 };

    /* 1) DC blocker (10 Hz). The first sample sets its state, so the microphone's
     *    DC offset does not start the call with a step. */
    int16_t x[ENC_X_HIST + DSTAR_PCM_FRAME];
    memcpy(x, v->inHist, sizeof(v->inHist));
    if (!v->encStarted) {
        v->encStarted = 1u;
        v->dcX = pcm[0];
    }
    uint32_t loud = 0u;
    for (unsigned i = 0u; i < DSTAR_PCM_FRAME; ++i) {
        v->dcY += ((int32_t)pcm[i] - v->dcX) * 256 - (v->dcY >> 7); /* Q8 */
        v->dcX = pcm[i];
        int16_t s = sat16((v->dcY + 128) >> 8);
        x[ENC_X_HIST + i] = s;
        loud |= (uint32_t)(s < 0 ? -s : s);
    }
    memcpy(v->inHist, x + DSTAR_PCM_FRAME, sizeof(v->inHist));

    /* Low-passed copy for the pitch search */
    memmove(v->lpHist, v->lpHist + DSTAR_PCM_FRAME,
            (ENC_LP_LEN - DSTAR_PCM_FRAME) * sizeof(int16_t));
    for (unsigned i = 0u; i < DSTAR_PCM_FRAME; ++i) {
        int32_t acc = 0;
        for (unsigned t = 0u; t < 15u; ++t)
            acc += (int32_t)x[ENC_X_HIST + i - 14u + t] * pitch_lpf[t];
        v->lpHist[ENC_LP_LEN - DSTAR_PCM_FRAME + i] = sat16(acc >> 15);
    }

    /* A silence frame only for a dead input. Pauses in speech are coded like any
     * other sound: silence frames there chop the words and make the receiver
     * start its prediction again on every syllable. */
    if (loud < 8u) {
        if (v->silRun < 255u)
            v->silRun++;
    } else {
        v->silRun = 0u;
    }
    if (v->silRun >= 6u) {
        b[0] = 124u;
        pack_fields(b, bits);
        v->encL = 0u;
        v->encCand.n = 0u;
        v->prevVoicingMask = 0u;
        return;
    }

    /* 2) Spectrum around the frame's centre and its level against the call's peak */
    const int16_t *mid = x + ENC_X_HIST + DSTAR_PCM_FRAME - ENC_CENTRE;
    int32_t s[512];
    int ex = 0;
    enc_spectrum(mid, s, &ex);

    uint64_t e2 = 0u;
    for (int i = -80; i < 80; ++i)
        e2 += (uint32_t)((int32_t)mid[i] * mid[i]);
    int32_t level = fast_log2_q11((uint32_t)(e2 / 160u) + 1u);
    v->peakLevel -= 34; /* 0.05 dB */
    if (level > v->peakLevel)
        v->peakLevel = level;
    /* 1 down to 25 dB under the peak, 0 from 42 dB, Q8 */
    int32_t quiet = clamp32(((level - v->peakLevel + 28574) * 256) / 11565, 0, 256);

    /* 3) Pitch */
    dstar_pitch_cand_t cand;
    enc_pitch_candidates(v->lpHist + ENC_LP_LEN - ENC_CENTRE + 7, ENC_CENTRE - 7, &cand);
    int ci = enc_track(v, &cand);
    bool pitched = (ci >= 0) && (cand.corr[ci] > 11469); /* 0.35 */
    if (pitched) {
        uint32_t w = enc_refine(s, cand.period[ci]);
        v->prevPeriod4 = (uint16_t)clamp32((int32_t)((UINT64_C(1) << 34) / w), 77, 490);
    } else if (v->prevPeriod4 == 0u) {
        v->prevPeriod4 = 160u;
    }
    b[0] = (uint16_t)find_pitch_index(v->prevPeriod4);
    if (pitched) { /* the best of the table's three nearest */
        unsigned near = b[0];
        uint32_t best = UINT32_MAX;
        for (unsigned i = (near > 0u) ? near - 1u : 0u; i <= near + 1u && i < DSTAR_PITCHES; ++i) {
            uint32_t e = enc_fit(s, w0[i], DSTAR_MAX_HARM, ENC_FIT_BINS, NULL);
            if (e < best) {
                best = e;
                b[0] = (uint16_t)i;
            }
        }
    }
    unsigned L = lengths[b[0]];
    uint32_t w0Val = w0[b[0]];

    /* 4) Voicing: how much of each 1 kHz band the harmonics explain */
    enc_harm_t h[DSTAR_MAX_HARM];
    memset(h, 0, sizeof(h));
    enc_fit(s, w0Val, L, 256u, h);
    uint64_t qe[4] = { 0 }, qn[4] = { 0 };
    for (unsigned l = 0u; l < L; ++l) {
        unsigned q = harm_band(w0Val, l) >> 1;
        qe[q] += h[l].err;
        qn[q] += h[l].en;
    }
    for (unsigned q = 0u; pitched && q < 4u; ++q) {
        uint8_t bit = (uint8_t)(8u >> q);
        /* 0.62, times or over 1.14 by the previous decision; half that when quiet.
         * Live speech coded by an IC-705 is voiced in every band of nearly all
         * its vowels; a tighter threshold leaves noise in them. */
        uint32_t th = (v->prevVoicingMask & bit) ? 182u : 140u;
        th = (th * (256u + (uint32_t)quiet)) >> 9;
        if ((qe[q] << 8) < qn[q] * th)
            b[1] |= bit;
    }
    v->prevVoicingMask = (uint8_t)b[1];

    /* 5) Log2 amplitudes in the decoder's model domain */
    int32_t logm[DSTAR_MAX_HARM];
    uint32_t fBin = w0Val >> 11; /* Q12 */
    for (unsigned l = 0u; l < L; ++l) {
        int32_t a;
        if (voicing[b[1]][harm_band(w0Val, l)]) {
            a = ((fast_log2_q11(h[l].amp2 + 1u)) >> 1) + ex * Q11 + ENC_VOICED_Q11;
        } else {
            /* band power, for a whole harmonic's width whatever bins it got */
            a = ((fast_log2_q11(h[l].en + 1u) + fast_log2_q11(fBin)
                  - fast_log2_q11((uint32_t)h[l].bins)) >> 1)
              + ex * Q11 + ENC_UNVOICED_Q11 - noise_gain[b[0]];
        }
        logm[l] = clamp32(a + ENC_LEVEL_Q11 - VOICE_GAIN_Q11, -6 * Q11, 13 * Q11);
    }

    enc_quantize(v, logm, L, w0Val, b);
    pack_fields(b, bits);
}

/* --- Decoder: AMBE-2400 dequantizer + phase-continuous MBE synthesizer + PLC --- */
static bool dequantize_frame(dstar_vocoder_t *v,
                             const uint8_t bits[DSTAR_AMBE_BITS],
                             dstar_mbe_params_t *out,
                             bool *isSilence)
{
    uint16_t b[9];
    unpack_fields(bits, b);
    *isSilence = false;

    if (b[0] >= DSTAR_PITCHES) {
        if (b[0] == 125u)
            return false; /* explicit bad/erasure frame */
        memset(out, 0, sizeof(*out));
        v->decL = 0u;
        *isSilence = true;
        return true;
    }

    unsigned L = lengths[b[0]];
    int32_t shape[DSTAR_MAX_HARM];
    int32_t avg = rebuild_shape(v->decLogm, v->decL, L, b, shape);

    int32_t gamma = 2 * gain[b[2]];
    int32_t offset = gamma - (fast_log2_q11(L) >> 1) - avg / (int32_t)L;
    v->decL = (uint8_t)L;

    out->L = (uint8_t)L;
    out->w0 = w0[b[0]];
    for (unsigned l = 0; l < L; ++l) {
        int32_t model = shape[l] + offset;
        v->decLogm[l] = sat16(model);
        unsigned bd = harm_band(out->w0, l);
        out->voicing[l] = voicing[b[1]][bd];
        out->logAmp[l]  = sat16(model + VOICE_GAIN_Q11 + (out->voicing[l] ? 0 : noise_gain[b[0]]));
    }
    return true;
}

/* Sharpen the formants the way IMBE decoders do (TIA-102.BABA, spectral
 * amplitude enhancement): harmonics above L/8 are weighted by how far they stand
 * from the envelope of the first two autocorrelation terms, keeping the energy. */
static void dec_enhance(dstar_mbe_params_t *p)
{
    unsigned L = p->L;
    int32_t top = INT32_MIN;
    int16_t cs[DSTAR_MAX_HARM];
    uint32_t r0 = 0u, after = 0u;
    int32_t r1 = 0;

    for (unsigned l = 0; l < L; ++l)
        if (p->logAmp[l] > top) top = p->logAmp[l];
    for (unsigned l = 0; l < L; ++l) {
        int32_t m = fast_exp2_q11(p->logAmp[l] - top + 12 * Q11); /* up to 4096 */
        uint32_t e = (uint32_t)(m * m) >> 4;
        cs[l] = cos_q32(p->w0 * (l + 1u));
        r0 += e;
        r1 += ((int32_t)(e >> 6) * cs[l]) >> 9;
    }
    if (r0 == 0u)
        return;
    int32_t rho = (int32_t)(((int64_t)r1 * 16384) / (int64_t)r0); /* Q14 */
    int32_t sq = (rho * rho) >> 14;
    int32_t rest = 16384 - sq;
    if (rest < 16) rest = 16;
    /* log2(0.96 pi / (w0 (1 - rho^2))), w0 = 2 pi f0: 0.48 / (f0 (1 - rho^2)) */
    int32_t base = -2169 - (fast_log2_q11(p->w0) - 32 * Q11) - (fast_log2_q11((uint32_t)rest) - 14 * Q11)
                 - (fast_log2_q11(r0) - 20 * Q11);
    for (unsigned l = 0; l < L; ++l) {
        if (8u * (l + 1u) > L) {
            int32_t near = 16384 + sq - ((rho * cs[l]) >> 14); /* 1 + rho^2 - 2 rho cos, Q14 */
            if (near < 1) near = 1;
            int32_t w = (2 * (p->logAmp[l] - top) + base
                       + fast_log2_q11((uint32_t)near) - 14 * Q11) >> 2;
            p->logAmp[l] = sat16(p->logAmp[l] + clamp32(w, -Q11, 539)); /* 0.5 to 1.2 */
        }
        int32_t m = fast_exp2_q11(p->logAmp[l] - top + 12 * Q11);
        after += (uint32_t)(m * m) >> 4;
    }
    int32_t fix = (fast_log2_q11(r0) - fast_log2_q11(after)) >> 1;
    for (unsigned l = 0; l < L; ++l)
        p->logAmp[l] = sat16(p->logAmp[l] + fix);
}

/* A frame's hand-over to the next: nothing up to DEC_FADE_AT, then a ramp */
#define DEC_FADE_AT  40u
#define DEC_FADE_LEN 80u

/* Amplitude from its log2, Q2 */
static int32_t dec_amp(int32_t logAmp)
{
    int32_t a = fast_exp2_q11(logAmp + 2 * Q11);
    return (a > 32000 * 4) ? 32000 * 4 : a;
}

/* One harmonic of constant frequency over samples from..to, faded in or out */
static void dec_tone(int32_t *acc, uint32_t ph, uint32_t step, int32_t amp, bool fadeIn)
{
    unsigned from = fadeIn ? DEC_FADE_AT : 0u;
    unsigned to = fadeIn ? DSTAR_PCM_FRAME : DEC_FADE_AT + DEC_FADE_LEN;
    int32_t slope = (amp * 128) / (int32_t)DEC_FADE_LEN; /* amp Q2, slope Q9 */
    int32_t a = fadeIn ? 0 : amp * 128;
    ph += step * from + (step >> 1);
    for (unsigned n = from; n < to; ++n, ph += step) {
        if (n >= DEC_FADE_AT && n < DEC_FADE_AT + DEC_FADE_LEN)
            a += fadeIn ? slope : -slope;
        acc[n] += ((a >> 7) * (cos_q32(ph) >> 1)) >> 14;
    }
}

/* The unvoiced harmonics: white noise shaped in frequency, 320 samples that
 * overlap with the previous frame's. acc in Q2. */
static void dec_noise(dstar_vocoder_t *v, const dstar_mbe_params_t *p, int32_t *acc)
{
    int32_t z[512], top = INT32_MIN;
    for (unsigned l = 0; l < p->L; ++l)
        if (!p->voicing[l] && p->logAmp[l] > top) top = p->logAmp[l];
    bool any = (top != INT32_MIN);

    if (any) {
        /* Random spectrum: re, im of bins 0..255, 15.625 Hz each */
        memset(z, 0, sizeof(z));
        uint32_t pos = 1u << 31; /* bin / harmonic spacing + 1/2, Q32 below idx */
        uint32_t spacing = p->w0 >> 11; /* bins per harmonic, Q12 */
        uint32_t inc = (uint32_t)((UINT64_C(1) << 44) / spacing);
        unsigned idx = 0u;
        for (unsigned k = 0u; k < 256u; ++k) {
            if (k > 0u) {
                uint32_t old = pos;
                pos += inc;
                if (pos < old) idx++;
            }
            if (idx > p->L)
                break;
            if (idx == 0u || p->voicing[idx - 1u])
                continue;
            int32_t m = fast_exp2_q11(p->logAmp[idx - 1u] - top + 9 * Q11);
            for (unsigned c = 0u; c < 2u; ++c) {
                /* four uniform bytes: close enough to a Gaussian, sigma 148 */
                v->noiseRng = v->noiseRng * 1664525u + 1013904223u;
                uint32_t r = v->noiseRng ^ (v->noiseRng >> 15);
                int32_t g = (int32_t)((r & 255u) + ((r >> 8) & 255u) + ((r >> 16) & 255u) + (r >> 24)) - 510;
                z[2u * k + c] = (m * g) >> 4;
            }
        }
        /* Two real sequences in one: 512 real samples from 256 complex points */
        z[1] = z[0] = 0;
        for (unsigned k = 1u; k <= 128u; ++k) {
            unsigned m = 256u - k;
            int32_t ar = z[2u * k], ai = z[2u * k + 1u], br = z[2u * m], bi = z[2u * m + 1u];
            int32_t er = (ar + br) >> 1, ei = (ai - bi) >> 1;
            int32_t dr = (ar - br) >> 1, di = (ai + bi) >> 1;
            int32_t wr = enc_sin(k + 128u), wi = -enc_sin(k);
            int32_t or_ = mul_r15(dr, wr) - mul_r15(di, wi);
            int32_t oi = mul_r15(dr, wi) + mul_r15(di, wr);
            z[2u * k] = er - oi;
            z[2u * k + 1u] = ei + or_;
            z[2u * m] = er + oi;
            z[2u * m + 1u] = or_ - ei;
        }
        int sh = cfft256(z);
        /* Bin level: 0.77 M / sqrt(spacing), sigma 148 * 2^9 / 2^4, output Q2 */
        int32_t lg = top + 2 * Q11 + sh * Q11 - DEC_NOISE_Q11 - ((fast_log2_q11(spacing) - 12 * Q11) >> 1);
        int32_t g = fast_exp2_q11(lg + 12 * Q11);
        for (unsigned n = 0u; n < 2u * DSTAR_PCM_FRAME; ++n)
            z[n] = clamp32((int32_t)(((int64_t)z[n] * g) >> 12), -(1 << 18), 1 << 18);
    }

    /* Power-complementary fades */
    for (unsigned n = 0u; n < DSTAR_PCM_FRAME; ++n) {
        int32_t up = (n < DEC_FADE_AT) ? 0 : 32767, dn = 32767 - up;
        if (n >= DEC_FADE_AT && n < DEC_FADE_AT + DEC_FADE_LEN) {
            uint32_t a = ((2u * (n - DEC_FADE_AT) + 1u) * (UINT32_C(1) << 30)) / (2u * DEC_FADE_LEN);
            dn = cos_q32(a);
            up = cos_q32(a - (UINT32_C(1) << 30));
        }
        acc[n] += v->noiseTail[n];
        if (any)
            acc[n] += mul_q15(z[n], (int16_t)up);
        v->noiseTail[n] = any ? mul_q15(z[n + DSTAR_PCM_FRAME], (int16_t)dn) : 0;
    }
}

void dstar_vocoder_decode(dstar_vocoder_t *v,
                          const uint8_t bits[DSTAR_AMBE_BITS],
                          int16_t pcm[DSTAR_PCM_FRAME])
{
    dstar_mbe_params_t cur;
    dstar_mbe_params_t *prev = &v->prevDec;
    bool silence = false;
    bool valid = (bits != NULL) && dequantize_frame(v, bits, &cur, &silence);

    if (valid) {
        v->plcCount = 0u;
        if (!silence)
            dec_enhance(&cur);
    } else {
        /* Smooth Packet Loss Concealment: repeat previous frame with gentle decay */
        if (v->plcCount < 255u)
            v->plcCount++;
        cur = *prev;
        if (v->plcCount > 6u) {
            cur.L = 0u;
            v->decL = 0u;
        }
        for (unsigned l = 0; l < cur.L; ++l)
            cur.logAmp[l] = sat16(cur.logAmp[l] - (Q11 / 3)); /* ~-2 dB/frame */
    }
    if (cur.L == 0u) /* silence: what was sounding fades out */
        cur.w0 = prev->w0;
    if (prev->L == 0u)
        prev->w0 = cur.w0;

    int32_t acc[DSTAR_PCM_FRAME]; /* Q2 */
    memset(acc, 0, sizeof(acc));

    /* Voiced harmonics. All phases advance with the mean pitch of both frames,
     * sounding or not, and each has a fixed offset: without it the harmonics
     * peak together once a period and the voice buzzes. */
    bool steady = (uint32_t)abs((int32_t)(cur.w0 - prev->w0)) < cur.w0 / 10u;
    uint32_t mean = prev->w0 + ((int32_t)(cur.w0 - prev->w0) >> 1);
    unsigned top = (cur.L > prev->L) ? cur.L : prev->L;
    for (unsigned l = 0; l < DSTAR_MAX_HARM; ++l) {
        uint32_t from = v->phase[l];
        uint32_t to = from + mean * (l + 1u) * DSTAR_PCM_FRAME;
        v->phase[l] = to;
        if (l >= top)
            continue;
        bool was = (l < prev->L) && prev->voicing[l], is = (l < cur.L) && cur.voicing[l];
        int32_t a0 = was ? dec_amp(prev->logAmp[l]) : 0, a1 = is ? dec_amp(cur.logAmp[l]) : 0;
        uint32_t s0 = prev->w0 * (l + 1u), s1 = cur.w0 * (l + 1u);
        if (was && is && steady && l < 7u) {
            /* one oscillator gliding in amplitude and frequency */
            int32_t bend = (int32_t)(s1 - s0) / (int32_t)DSTAR_PCM_FRAME;
            int32_t aStep = ((a1 - a0) * 128) / (int32_t)DSTAR_PCM_FRAME, a = a0 * 128;
            uint32_t ph = from + (s0 >> 1), st = s0 + (uint32_t)(bend / 2);
            for (unsigned n = 0; n < DSTAR_PCM_FRAME; ++n) {
                acc[n] += ((a >> 7) * (cos_q32(ph) >> 1)) >> 14;
                ph += st;
                st += (uint32_t)bend;
                a += aStep;
            }
        } else {
            if (was) dec_tone(acc, from, s0, a0, false);
            if (is)  dec_tone(acc, to - s1 * DSTAR_PCM_FRAME, s1, a1, true);
        }
    }

    dec_noise(v, &cur, acc);

    /* Loud speech is turned down as a whole, quickly, and comes back slowly.
     * The soft knee is left for what gets through in the meantime. */
    int32_t peak = 1;
    for (unsigned n = 0; n < DSTAR_PCM_FRAME; ++n) {
        acc[n] >>= 2;
        int32_t m = (acc[n] < 0) ? -acc[n] : acc[n];
        if (m > peak) peak = m;
    }
    int32_t gain0 = v->decGain, gain1 = gain0 + (gain0 >> 6);
    if (gain1 > 16384) gain1 = 16384;
    if (peak > 24000) {
        int32_t most = (24000 * 16384) / peak;
        if (gain1 > most) gain1 = most;
    }
    v->decGain = (int16_t)gain1;
    for (unsigned n = 0; n < DSTAR_PCM_FRAME; ++n) {
        int32_t g = (n < 32u) ? gain0 + (gain1 - gain0) * (int32_t)n / 32 : gain1; /* Q14 */
        int32_t s = (int32_t)(((int64_t)acc[n] * g) >> 14);
        if (s > 24000) {
            s = 24000 + ((s - 24000) >> 2);
            if (s > 31500) s = 31500;
        } else if (s < -24000) {
            s = -24000 + ((s + 24000) >> 2);
            if (s < -31500) s = -31500;
        }
        pcm[n] = (int16_t)s;
    }

    v->prevDec = cur;
}
