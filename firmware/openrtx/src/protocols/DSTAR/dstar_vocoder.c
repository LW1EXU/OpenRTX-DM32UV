/*
 * SPDX-FileCopyrightText: Copyright 2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 *
 * Clean-room fast fixed-point AMBE-2400 vocoder for OpenRTX DM-32UV.
 * Uses ISC-licensed standard AMBE-2400 codebook tables (dstar_ambe_tables.h)
 * for bit-exact interoperability with hardware AMBE-2000/2020/3000 radios.
 */
#include "dstar_vocoder.h"
#include "dstar_ambe_tables.h"
#include <limits.h>
#include <string.h>

#define Q11            2048
#define VOICE_GAIN_Q11 5751   /* log2(7) in Q11 */
#define PREDICT_Q15    21299  /* 0.65 in Q15 */
#define FFT_N          256
#define FFT_HALF       128
#define WIN_LEN        200    /* 200-sample Hamming window centered in 256-pt FFT */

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

/* Quarter-wave sine table (65 entries: 0..pi/2 in Q15) for fast trig & FFT */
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

/* 15-tap 1.1 kHz LPF for pitch extraction (8 kHz -> 4 kHz decimation) */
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

/* 128-point complex radix-2 DIT FFT (used for 256-point real FFT) */
static void cfft128(int32_t *z)
{
    const int n = FFT_HALF;
    for (int i = 1, j = 0; i < n; ++i) {
        int bit = n >> 1;
        for (; j & bit; bit >>= 1) j ^= bit;
        j |= bit;
        if (i < j) {
            int32_t tr = z[2 * i], ti = z[2 * i + 1];
            z[2 * i] = z[2 * j]; z[2 * i + 1] = z[2 * j + 1];
            z[2 * j] = tr;       z[2 * j + 1] = ti;
        }
    }
    for (int len = 2, step = 128; len <= n; len <<= 1, step >>= 1) {
        int half = len >> 1;
        for (int k = 0; k < half; ++k) {
            int16_t wr = sin_idx256((uint32_t)(k * step + 64));
            int16_t wi = (int16_t)(-sin_idx256((uint32_t)(k * step)));
            for (int i = k; i < n; i += len) {
                int32_t *a = z + 2 * i;
                int32_t *b = z + 2 * (i + half);
                int32_t tr = mul_q15(b[0], wr) - mul_q15(b[1], wi);
                int32_t ti = mul_q15(b[0], wi) + mul_q15(b[1], wr);
                b[0] = a[0] - tr;
                b[1] = a[1] - ti;
                a[0] += tr;
                a[1] += ti;
            }
        }
    }
}

/* 256-point real FFT -> magnitude squared power[0..127] (scaled >> 12) */
static void rfft256_power(const int16_t x[FFT_N], uint32_t power[FFT_HALF])
{
    int32_t z[FFT_N];
    for (int i = 0; i < FFT_HALF; ++i) {
        z[2 * i]     = (int32_t)x[2 * i] >> 1;
        z[2 * i + 1] = (int32_t)x[2 * i + 1] >> 1;
    }
    cfft128(z);

    /* Unpack N=128 complex FFT into 128 positive-frequency real bins */
    int32_t dc = z[0] + z[1];
    power[0] = (uint32_t)(((int64_t)dc * dc) >> 12);

    for (int k = 1; k < FFT_HALF; ++k) {
        int nk = FFT_HALF - k;
        int32_t xr1 = (z[2 * k] + z[2 * nk]) >> 1;
        int32_t xi1 = (z[2 * k + 1] - z[2 * nk + 1]) >> 1;
        int32_t xr2 = (z[2 * k + 1] + z[2 * nk + 1]) >> 1;
        int32_t xi2 = (z[2 * nk] - z[2 * k]) >> 1;

        /* Twiddle W_256^k = cos(2*pi*k/256) - j*sin(2*pi*k/256) */
        int16_t wr = sin_idx256((uint32_t)(k + 64));
        int16_t wi = (int16_t)(-sin_idx256((uint32_t)k));
        int32_t tr = mul_q15(xr2, wr) - mul_q15(xi2, wi);
        int32_t ti = mul_q15(xr2, wi) + mul_q15(xi2, wr);

        int32_t re = xr1 + tr;
        int32_t im = xi1 + ti;
        int64_t p = ((int64_t)re * re + (int64_t)im * im) >> 12;
        power[k] = (p > UINT32_MAX) ? UINT32_MAX : (uint32_t)p;
    }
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

static void dct_forward(const int32_t *in, unsigned n, int32_t *out, unsigned count)
{
    uint32_t step = UINT32_C(0x40000000) / n;
    for (unsigned k = 0; k < count; ++k) {
        int32_t sum = 0;
        uint32_t ph = step * k;
        uint32_t dph = 2u * ph;
        for (unsigned i = 0; i < n; ++i, ph += dph)
            sum += mul_q15(in[i], cos_q32(ph));
        out[k] = sum / (int32_t)n;
    }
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
    unsigned lo = 0u, hi = 119u;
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
}

/* --- Encoder: fast pitch + 256-pt real FFT harmonic estimator + AMBE-2400 VQ --- */
void dstar_vocoder_encode(dstar_vocoder_t *v,
                          const int16_t pcm[DSTAR_PCM_FRAME],
                          uint8_t bits[DSTAR_AMBE_BITS])
{
    uint16_t b[9] = { 0 };

    /* 1) DC block + frame energy check */
    int16_t cur[DSTAR_PCM_FRAME];
    uint64_t energy = 0u;
    for (unsigned i = 0; i < DSTAR_PCM_FRAME; ++i) {
        int32_t x = pcm[i];
        int32_t y = ((v->dcY * 31) >> 5) + x - v->dcX;
        v->dcX = x;
        v->dcY = y;
        int16_t s = sat16(y);
        cur[i] = s;
        energy += (uint64_t)((int32_t)s * (int32_t)s);
    }

    /* Update 2x decimated low-passed history for pitch autocorrelation */
    memmove(v->lpHist, v->lpHist + 80, (168u - 80u) * sizeof(int16_t));
    for (unsigned i = 0; i < DSTAR_PCM_FRAME; ++i) {
        memmove(v->lpBuf, v->lpBuf + 1, 14u * sizeof(int16_t));
        v->lpBuf[14] = cur[i];
        if ((i & 1u) == 1u) {
            int32_t acc = 0;
            for (unsigned t = 0; t < 15u; ++t)
                acc += (int32_t)v->lpBuf[t] * (int32_t)pitch_lpf[t];
            v->lpHist[88u + (i >> 1)] = sat16(acc >> 15);
        }
    }

    /* Silence gate with 120 ms hangover so brief inter-syllable pauses and
     * plosive closures do not reset decGamma=0 on hardware AMBE-3000 radios. */
    uint32_t meanSq = (uint32_t)(energy / DSTAR_PCM_FRAME);
    if (meanSq < 900u) {
        if (v->silRun < 255u)
            v->silRun++;
        if (v->silRun >= 6u) {
            b[0] = 124u;
            pack_fields(b, bits);
            v->encL = 0u;
            v->encGamma = 0;
            v->prevPeriod4 = 0u;
            v->prevVoicingMask = 0u;
            memcpy(v->inHist, cur + (DSTAR_PCM_FRAME - 96u), 96u * sizeof(int16_t));
            return;
        }
    } else {
        v->silRun = 0u;
    }

    /* 2) Normalized autocorrelation pitch estimation at 4 kHz (lags 10..58 -> 20..116 at 8 kHz) */
    int16_t nl[168];
    int32_t peakLp = 1;
    for (unsigned i = 0; i < 168u; ++i) {
        int32_t a = v->lpHist[i] < 0 ? -v->lpHist[i] : v->lpHist[i];
        if (a > peakLp) peakLp = a;
    }
    int sh = (peakLp > 1024) ? (21 - __builtin_clz((uint32_t)peakLp)) : 0;
    if (sh < 0) sh = 0;
    for (unsigned i = 0; i < 168u; ++i)
        nl[i] = (int16_t)(v->lpHist[i] >> sh);

    const int16_t *ax = nl + 64; /* 104-sample window */
    int32_t e0 = 1;
    for (int i = 0; i < 104; ++i)
        e0 += (int32_t)ax[i] * ax[i];

    int32_t bestCorr = 0;
    int bestLag = 24;
    int32_t corrTab[60];
    memset(corrTab, 0, sizeof(corrTab));

    for (int lag = 10; lag <= 58; ++lag) {
        int32_t num = 0, et = 1;
        for (int i = 0; i < 104; ++i) {
            int32_t bval = ax[i - lag];
            num += (int32_t)ax[i] * bval;
            et  += bval * bval;
        }
        int32_t c = 0;
        if (num > 0) {
            /* Normalized correlation Q10: 1024 * num / sqrt(e0 * et) */
            int32_t logN = fast_log2_q11((uint32_t)num);
            int32_t logD = (fast_log2_q11((uint32_t)e0) + fast_log2_q11((uint32_t)et)) >> 1;
            int32_t diff = logN - logD; /* <= 0 */
            c = fast_exp2_q11(diff + (10 * Q11));
        }
        corrTab[lag] = c;
    }

    /* Select strongest local peak with gentle anti-formant bias against very
     * short lags (< 16 -> > 250 Hz) unless they clearly dominate, preventing
     * single-frame jumps to F1 resonance on adult voices. */
    int32_t bestScore = 0;
    for (int lag = 11; lag <= 57; ++lag) {
        int32_t c = corrTab[lag];
        if (c < corrTab[lag - 1] || c < corrTab[lag + 1])
            continue;
        int32_t score = (lag < 16) ? ((c * 90) / 100) : c;
        if (score > bestScore) {
            bestScore = score;
            bestCorr = c;
            bestLag = lag;
        }
    }
    if (bestScore == 0) {
        for (int lag = 10; lag <= 58; ++lag) {
            if (corrTab[lag] > bestCorr) {
                bestCorr = corrTab[lag];
                bestLag = lag;
            }
        }
    }

    /* Octave-doubling guard: only halve lag when half-period correlation is
     * genuinely equal (>= 95%), avoiding false jumps to 2nd harmonic on male voices. */
    int halfLag = bestLag >> 1;
    if (halfLag >= 10 && corrTab[halfLag] * 100 >= bestCorr * 95) {
        bestLag = halfLag;
        bestCorr = corrTab[halfLag];
    } else {
        int thirdLag = bestLag / 3;
        if (thirdLag >= 10 && corrTab[thirdLag] * 100 >= bestCorr * 96) {
            bestLag = thirdLag;
            bestCorr = corrTab[thirdLag];
        }
    }
    /* Smooth continuity with previous frame pitch to prevent single-frame octave glitches */
    if (v->prevPeriod4 != 0u) {
        int prevLag = (int)(v->prevPeriod4 / 8u);
        if (prevLag >= 11 && prevLag <= 57) {
            int locBest = prevLag;
            for (int d = -4; d <= 4; ++d) {
                int l = prevLag + d;
                if (l >= 10 && l <= 58 && corrTab[l] > corrTab[locBest])
                    locBest = l;
            }
            if (corrTab[locBest] >= 360 && corrTab[locBest] * 100 >= bestCorr * 72) {
                bestLag = locBest;
                bestCorr = corrTab[locBest];
            }
        }
    }

    /* Parabolic quarter-sample pitch refinement */
    uint16_t p4 = (uint16_t)(bestLag * 8);
    if (bestLag > 10 && bestLag < 58) {
        int32_t cm = corrTab[bestLag - 1];
        int32_t c0 = corrTab[bestLag];
        int32_t cp = corrTab[bestLag + 1];
        int32_t den = (cm - 2 * c0 + cp);
        if (den < -4) {
            int32_t delta = ((cm - cp) * 4) / den; /* in quarter-samples at 8 kHz */
            delta = clamp32(delta, -4, 4);
            p4 = (uint16_t)((int32_t)p4 + delta);
        }
    }

    bool pitched = (bestCorr >= 340); /* ~0.33 normalized correlation */
    b[0] = (uint16_t)(pitched ? find_pitch_index(p4) : 80u);
    v->prevPeriod4 = pitched ? period4[b[0]] : 0u;

    unsigned L = lengths[b[0]];
    uint32_t w0Val = w0[b[0]];

    /* 3) 256-point Hamming-windowed real FFT */
    int16_t fftIn[FFT_N];
    memset(fftIn, 0, sizeof(fftIn));
    /* Place 200 samples (40 from inHist tail + 160 current) centered in 256-pt buffer */
    for (int i = 0; i < WIN_LEN; ++i) {
        int16_t s = (i < 40) ? v->inHist[96 - 40 + i] : cur[i - 40];
        /* Hamming window: 0.54 - 0.46 * cos(2*pi*i / 199) in Q15 */
        uint32_t ang = ((uint32_t)i * 256u) / (WIN_LEN - 1u);
        int32_t w = 17695 - (((int32_t)15073 * sin_idx256(ang + 64u)) >> 15);
        fftIn[i + 28] = (int16_t)mul_q15(s, (int16_t)w);
    }
    memcpy(v->inHist, cur + (DSTAR_PCM_FRAME - 96u), 96u * sizeof(int16_t));

    uint32_t power[FFT_HALF];
    rfft256_power(fftIn, power);

    /* 4) Estimate per-harmonic log2 amplitudes & MBE harmonic-to-valley voicing
     *    across the 4 AMBE-2400 frequency quartiles (0-1, 1-2, 2-3, 3-4 kHz). */
    int32_t logAmp[DSTAR_MAX_HARM];
    int32_t maxLogAmp = -32 * Q11;
    uint64_t qHarm[4] = { 0 };
    uint64_t qVal[4]  = { 0 };

    /* Bin spacing in Q8: (w0Val / 2^32) * 256 = w0Val >> 24 (in bins), Q8 = w0Val >> 16 */
    uint32_t stepBinQ8 = w0Val >> 16;
    for (unsigned l = 0; l < L; ++l) {
        uint32_t centerQ8 = stepBinQ8 * (l + 1u);
        int lo = (int)((centerQ8 - (stepBinQ8 >> 1) + 128u) >> 8);
        int hi = (int)((centerQ8 + (stepBinQ8 >> 1) + 128u) >> 8);
        if (lo < 1) lo = 1;
        if (hi >= FFT_HALF) hi = FFT_HALF - 1;
        if (hi < lo) hi = lo;

        uint32_t sumP = 1u;
        for (int k = lo; k <= hi; ++k)
            sumP += power[k];

        /* Measure harmonic-lobe concentration vs inter-harmonic valley energy.
         * Allow +/-1 bin tracking around centerQ8 so minor pitch quantization
         * drift at high harmonics (2-4 kHz) does not misclassify vowels as noise. */
        unsigned q = harm_band(w0Val, l) >> 1;
        int cBin = (int)((centerQ8 + 128u) >> 8);
        if (cBin < 1) cBin = 1;
        if (cBin >= FFT_HALF) cBin = FFT_HALF - 1;

        int pLo = (cBin > lo) ? (cBin - 1) : lo;
        int pHi = (cBin < hi) ? (cBin + 1) : hi;
        int kPeak = cBin;
        uint32_t peakP = power[cBin];
        for (int k = pLo; k <= pHi; ++k) {
            if (power[k] > peakP) {
                peakP = power[k];
                kPeak = k;
            }
        }
        uint32_t hP = peakP;
        if (stepBinQ8 >= 768u) {
            /* Add stronger adjacent bin to capture full Hamming main lobe */
            uint32_t pL = (kPeak > lo) ? power[kPeak - 1] : 0u;
            uint32_t pR = (kPeak < hi) ? power[kPeak + 1] : 0u;
            hP += (pL > pR) ? pL : pR;
            /* Compare harmonic lobe against valley bin midway to next harmonic */
            int vBin = (int)((centerQ8 + (stepBinQ8 >> 1) + 128u) >> 8);
            if (vBin < 1) vBin = 1;
            if (vBin >= FFT_HALF) vBin = FFT_HALF - 1;
            /* Avoid colliding with the tracked peak bin if pitch drifted */
            if (vBin == kPeak && vBin + 1 < FFT_HALF) vBin++;
            qHarm[q] += hP;
            qVal[q]  += (uint64_t)power[vBin] + 1u;
        } else {
            int vBin = (int)((centerQ8 + (stepBinQ8 >> 1) + 128u) >> 8);
            if (vBin < 1) vBin = 1;
            if (vBin >= FFT_HALF) vBin = FFT_HALF - 1;
            qHarm[q] += hP << 1;
            qVal[q]  += (uint64_t)power[vBin] + 1u;
        }

        /* Exact 0 dB unity calibration for 200-sample Hamming in 256-pt rfft >> 12
         * (verified: log2(A)*2048 - (fast_log2_q11(sumP) >> 1) == +1736). */
        int32_t a = (fast_log2_q11(sumP) >> 1) + 1736;
        logAmp[l] = a;
        if (a > maxLogAmp)
            maxLogAmp = a;
    }

    /* Choose 4-bit voicing mask b[1] in 0..15 (voicing[b1] maps bit 3..0 to
     * band pairs (0,1), (2,3), (4,5), (6,7)) with mild hysteresis to prevent
     * 25 Hz frame-to-frame voicing chatter. */
    if (pitched) {
        uint8_t mask = 0u;
        /* Quartile 0 (0-1 kHz): time-domain autocorrelation is measured over 0-1.1 kHz */
        bool prevQ0 = (v->prevVoicingMask & 8u) != 0u;
        int32_t corrThresh0 = prevQ0 ? 380 : 440;
        if (bestCorr >= corrThresh0 ||
            (bestCorr >= 340 && qHarm[0] >= qVal[0] * (prevQ0 ? 4u : 5u))) {
            mask |= 8u;
        }
        /* Quartiles 1..3 (1-4 kHz): harmonic-to-valley spectral contrast.
         * White noise with +/-1 bin tracking averages qHarm/qVal ~= 2.8..3.3;
         * voiced speech harmonics exceed 5.5..20+. */
        static const uint32_t baseThresh[4] = { 4u, 5u, 6u, 7u };
        for (unsigned q = 1u; q < 4u; ++q) {
            uint8_t bit = (uint8_t)(8u >> q);
            uint32_t th = baseThresh[q];
            if (bestCorr >= 680)
                th = (th > 4u) ? (th - 1u) : 4u;
            /* Hysteresis prevents boundary flip-flopping on steady vowels */
            bool wasV = (v->prevVoicingMask & bit) != 0u;
            uint32_t numMul = wasV ? 82u : 100u;
            if (qHarm[q] * 100u >= qVal[q] * th * numMul)
                mask |= bit;
        }
        /* Speech physics guard: upper quartile voicing requires low-band periodicity */
        if ((mask & 8u) == 0u && bestCorr < 520)
            mask = 0u;
        b[1] = mask;
        v->prevVoicingMask = mask;
    } else {
        b[1] = 0u; /* all unvoiced */
        v->prevVoicingMask = 0u;
    }

    /* 5) AMBE-2400 predictive spectral envelope quantization (b[2..8]) */
    int32_t residual[DSTAR_MAX_HARM];
    predict_logm(v->encLogm, v->encL, L, residual);

    /* Floor deep spectral nulls at -30 dB below frame peak so DCT bits stay
     * focused on audible formants instead of chasing digital silence bins. */
    int32_t floorAmp = maxLogAmp - (5 * Q11);
    int32_t sumRes = 0;
    for (unsigned l = 0; l < L; ++l) {
        unsigned bd = harm_band(w0Val, l);
        int32_t amp = (logAmp[l] < floorAmp) ? floorAmp : logAmp[l];
        int32_t a = amp - VOICE_GAIN_Q11;
        if (!voicing[b[1]][bd]) {
            /* Compensate FFT Hamming ENBW (+3 dB in summed noise bins) before
             * undoing decoder noise_gain so unvoiced fricatives stay 0 dB unity
             * and do not push b[2] into saturation. */
            a = a - (Q11 >> 1) - noise_gain[b[0]];
        }
        a = clamp32(a, -6 * Q11, 13 * Q11);
        residual[l] = a - residual[l];
        sumRes += residual[l];
    }

    int32_t mean = sumRes / (int32_t)L;
    int32_t delta = mean + (fast_log2_q11(L) >> 1) - (v->encGamma >> 1);
    b[2] = (uint16_t)vq_nearest(&delta, gain, 64u, 1u, 1u, 1u);

    for (unsigned l = 0; l < L; ++l)
        residual[l] -= mean;

    int32_t r[8], g[8], dct[6];
    unsigned at = 0u;
    for (unsigned blk = 0; blk < 4u; ++blk) {
        unsigned cnt = blocks[L][blk];
        unsigned need = (cnt < 6u) ? cnt : 6u;
        dct_forward(&residual[at], cnt, dct, need);
        r[blk * 2u]      = dct[0] + mul_q15(dct[1], 23170) * 2; /* sqrt(2) * dct[1] */
        r[blk * 2u + 1u] = dct[0] - mul_q15(dct[1], 23170) * 2;
        b[5u + blk] = (uint16_t)vq_nearest(dct + 2, hoc_tbl[blk][0], 16u, 4u,
                                           (need > 2u) ? (need - 2u) : 0u,
                                           (blk == 3u) ? 2u : 1u);
        at += cnt;
    }
    dct_forward(r, 8u, g, 8u);
    b[3] = (uint16_t)vq_nearest(g + 1, prba24[0], 512u, 3u, 3u, 1u);
    b[4] = (uint16_t)vq_nearest(g + 4, prba58[0], 128u, 4u, 4u, 1u);

    /* Update encoder prediction state identically to how decoder reconstructs it */
    int32_t shape[DSTAR_MAX_HARM], low[8], coeff[6];
    predict_logm(v->encLogm, v->encL, L, shape);
    prba_expand(b, low);
    int32_t avg = 0;
    at = 0u;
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
    int32_t gamma = gain[b[2]] + (v->encGamma >> 1);
    int32_t offset = gamma - (fast_log2_q11(L) >> 1) - avg / (int32_t)L;
    v->encL = (uint8_t)L;
    v->encGamma = sat16(gamma);
    for (unsigned l = 0; l < L; ++l)
        v->encLogm[l] = sat16(shape[l] + offset);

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

    if (b[0] >= 120u) {
        if (b[0] == 125u)
            return false; /* explicit bad/erasure frame */
        memset(out, 0, sizeof(*out));
        v->decL = 0u;
        v->decGamma = 0;
        *isSilence = true;
        return true;
    }

    unsigned L = lengths[b[0]];
    int32_t shape[DSTAR_MAX_HARM], low[8], coeff[6];
    predict_logm(v->decLogm, v->decL, L, shape);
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

    int32_t gamma = gain[b[2]] + (v->decGamma >> 1);
    int32_t offset = gamma - (fast_log2_q11(L) >> 1) - avg / (int32_t)L;
    v->decL = (uint8_t)L;
    v->decGamma = sat16(gamma);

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

void dstar_vocoder_decode(dstar_vocoder_t *v,
                          const uint8_t bits[DSTAR_AMBE_BITS],
                          int16_t pcm[DSTAR_PCM_FRAME])
{
    dstar_mbe_params_t cur;
    bool silence = false;
    bool valid = (bits != NULL) && dequantize_frame(v, bits, &cur, &silence);

    if (!valid) {
        /* Smooth Packet Loss Concealment: repeat previous frame with gentle decay */
        v->plcCount++;
        if (v->plcCount > 6u || v->prevDec.L == 0u) {
            memset(pcm, 0, DSTAR_PCM_FRAME * sizeof(int16_t));
            v->prevDec.L = 0u;
            v->decL = 0u;
            v->decGamma = 0;
            return;
        }
        cur = v->prevDec;
        for (unsigned l = 0; l < cur.L; ++l)
            cur.logAmp[l] = (int16_t)(cur.logAmp[l] - (Q11 / 3)); /* ~-2 dB/frame */
    } else {
        v->plcCount = 0u;
        if (silence) {
            memset(pcm, 0, DSTAR_PCM_FRAME * sizeof(int16_t));
            v->prevDec.L = 0u;
            return;
        }
    }

    int32_t acc[DSTAR_PCM_FRAME];
    memset(acc, 0, sizeof(acc));

    /* Synthesize voiced harmonics (phase-continuous oscillators) and unvoiced
     * harmonics (phase-randomized oscillators with slight pitch jitter). */
    for (unsigned l = 0; l < cur.L; ++l) {
        int32_t ampTarget = fast_exp2_q11(cur.logAmp[l]);
        if (ampTarget > 14000) ampTarget = 14000;

        int32_t ampStart = ampTarget;
        if (l < v->prevDec.L) {
            ampStart = fast_exp2_q11(v->prevDec.logAmp[l]);
            if (ampStart > 14000) ampStart = 14000;
        } else {
            ampStart = 0;
        }

        uint32_t step = cur.w0 * (l + 1u);
        uint32_t ph = v->phase[l];
        if (!cur.voicing[l]) {
            /* Unvoiced: randomize starting phase and slight frequency jitter
             * to produce natural band-shaped consonant noise */
            v->noiseRng = v->noiseRng * 1664525u + 1013904223u;
            ph = v->noiseRng;
            step += (uint32_t)((int32_t)(v->noiseRng >> 24) - 128) * 65536u;
            ampTarget = (ampTarget * 5) >> 3;
            ampStart  = (ampStart  * 5) >> 3;
        }

        int32_t ampStepQ8 = ((ampTarget - ampStart) << 8) / (int32_t)DSTAR_PCM_FRAME;
        int32_t ampQ8 = ampStart << 8;

        for (unsigned n = 0; n < DSTAR_PCM_FRAME; ++n) {
            int32_t amp = ampQ8 >> 8;
            acc[n] += (amp * (int32_t)cos_q32(ph)) >> 15;
            ph += step;
            ampQ8 += ampStepQ8;
        }
        v->phase[l] = ph;
    }

    /* Soft-knee limiter for clean headroom with zero hard clipping */
    for (unsigned n = 0; n < DSTAR_PCM_FRAME; ++n) {
        int32_t s = acc[n];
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
