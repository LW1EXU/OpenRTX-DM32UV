/*
 * SPDX-License-Identifier: GPL-3.0-or-later
 * Demodulador APRS experimental (banco). Punto fijo, apto CK803S sin FPU.
 * Técnicas estándar (clean-room):
 *  - BPF FIR 900..2500 Hz previo (OPT_BPF)
 *  - correladores en cuadratura de 1 bit para 1200/2200 Hz
 *  - AGC por tono (envolvente pico ataque rápido / caída lenta): la decisión
 *    usa amplitudes normalizadas -> el twist se compensa solo (OPT_AGC)
 *  - PLL de reloj de bit con tirón fuerte buscando y suave enganchado (OPT_PLL2)
 *  - corrección de 1 bit por fuerza bruta cuando falla el CRC (OPT_FIX1)
 *  - varios slicers con sesgo de decisión distinto (NSLICE)
 */
#include "demod2.h"
#include <string.h>

/* aprs_parseAx25Ui() valida CRC y extrae campos */
#include "protocols/APRS/aprs.h"

/* FIR pasabanda 900..2500 Hz @8 kHz, 15 taps, ventana Hamming, Q15 */
static const int16_t bpf15[15] = {
    212, 38, 0, 739, -2587, -6852, 2562, 12289, 2562, -6852, -2587, 739, 0, 38, 212
};

static const int16_t cosLut40[40] = {
     16384,  16182,  15582,  14598,  13255,  11585,   9630,   7438,   5063,   2563,
         0,  -2563,  -5063,  -7438,  -9630, -11585, -13255, -14598, -15582, -16182,
    -16384, -16182, -15582, -14598, -13255, -11585,  -9630,  -7438,  -5063,  -2563,
         0,   2563,   5063,   7438,   9630,  11585,  13255,  14598,  15582,  16182,
};

/* sesgo de decisión por slicer (Q8 sobre amplitudes normalizadas) */
static const int16_t sliceBias[D2_MAX_SLICERS] = { 0, -40, 40, -80, 80, -120, 120, 0 };

static uint32_t isqrt64(uint64_t v)
{
    uint64_t r = 0, b = (uint64_t)1 << 62;
    while (b > v) b >>= 2;
    while (b) {
        if (v >= r + b) { v -= r + b; r = (r >> 1) + b; }
        else r >>= 1;
        b >>= 2;
    }
    return (uint32_t)r;
}

void d2_init(d2_t *d, uint32_t opts, int nslice, d2_cb_t cb, void *ctx)
{
    memset(d, 0, sizeof(*d));
    d->opts = opts;
    d->nslice = (nslice < 1) ? 1 : (nslice > D2_MAX_SLICERS ? D2_MAX_SLICERS : nslice);
    d->cb = cb;
    d->ctx = ctx;
    d->markPk = d->spacePk = 1 << 10;
}

static uint16_t crc16(const uint8_t *p, size_t n)
{
    uint16_t c = 0xFFFF;
    while (n--) {
        c ^= *p++;
        for (int i = 0; i < 8; i++) c = (c & 1) ? (c >> 1) ^ 0x8408 : c >> 1;
    }
    return (uint16_t)~c;
}

static void endFrame(d2_t *d, d2_slicer_t *s)
{
    if (!s->inFrame || s->bitCount < (18u * 8u + 7u)) return;
    uint16_t bits = (uint16_t)(s->bitCount - 7u);
    if (bits & 7u) return;
    size_t n = bits >> 3;
    if (n < 18u || n > D2_MAXLEN) return;
    aprsPacket_t pkt;
    bool ok = aprs_parseAx25Ui(s->buf, n, &pkt);
    if (!ok && (d->opts & OPT_FIX1)) {
        uint16_t rx = (uint16_t)s->buf[n - 2] | ((uint16_t)s->buf[n - 1] << 8);
        (void)rx;
        for (size_t bi = 0; bi < (n - 2) * 8 && !ok; bi++) {
            s->buf[bi >> 3] ^= (uint8_t)(1u << (bi & 7));
            uint16_t c = crc16(s->buf, n - 2);
            uint16_t r2 = (uint16_t)s->buf[n - 2] | ((uint16_t)s->buf[n - 1] << 8);
            if (c == r2) { ok = aprs_parseAx25Ui(s->buf, n, &pkt); if (ok) d->fixed++; }
            if (!ok) s->buf[bi >> 3] ^= (uint8_t)(1u << (bi & 7));
        }
    }
    if (!ok) { d->crcErr++; return; }
    uint16_t fcs = (uint16_t)s->buf[n - 2] | ((uint16_t)s->buf[n - 1] << 8);
    if (fcs == d->lastFcs && (d->nsamp - d->lastSamp) < 4000u) return;
    d->lastFcs = fcs; d->lastSamp = d->nsamp; d->decoded++;
    if (d->cb) d->cb(&pkt, d->ctx);
}

static void pushBit(d2_t *d, d2_slicer_t *s, uint8_t bit)
{
    if (bit) {
        if (++s->ones >= 7u) { s->ones = 7u; s->inFrame = false; s->bitCount = 0; return; }
    } else {
        if (s->ones == 6u) {
            if (s->inFrame && s->bitCount == 7u) d->flags++;
            endFrame(d, s);
            s->inFrame = true; s->bitCount = 0; s->ones = 0; s->lockCnt = 8;
            return;
        }
        if (s->ones == 5u) { s->ones = 0; return; }
        s->ones = 0;
    }
    if (!s->inFrame) return;
    if (s->bitCount >= D2_MAXLEN * 8u + 8u) { s->inFrame = false; s->bitCount = 0; return; }
    uint8_t *b = &s->buf[s->bitCount >> 3];
    uint8_t m = (uint8_t)(1u << (s->bitCount & 7u));
    if (bit) *b |= m; else *b &= (uint8_t)~m;
    s->bitCount++;
}

#define BIT_STEP 644245094u /* 2^32*1200/8000 */

static void slicerStep(d2_t *d, d2_slicer_t *s, int32_t soft)
{
    uint8_t lvl = soft > 0;
    if (lvl != s->prev) {
        int32_t err = (int32_t)s->phase;
        int32_t pull;
        if (d->opts & OPT_PLL2)
            pull = (s->inFrame && s->lockCnt) ? 45 : 150; /* /256 */
        else
            pull = 77;
        s->phase -= (uint32_t)(((int64_t)err * pull) >> 8);
        s->prev = lvl;
    }
    uint32_t before = s->phase;
    s->phase += BIT_STEP;
    if (before < 0x80000000u && s->phase >= 0x80000000u) {
        uint8_t bit = (lvl == s->lastTone) ? 1u : 0u;
        s->lastTone = lvl;
        pushBit(d, s, bit);
    }
}

void d2_feed(d2_t *d, const int16_t *x, size_t n)
{
    for (size_t k = 0; k < n; k++) {
        int32_t raw = x[k];
        d->dc += ((raw << 8) - d->dc) >> 6;
        int32_t v = raw - (d->dc >> 8);
        if (d->opts & OPT_BPF) {
            d->fir[d->firPos] = (int16_t)(v > 32767 ? 32767 : (v < -32767 ? -32767 : v));
            int32_t acc = 0;
            for (int t = 0; t < 15; t++) acc += (int32_t)bpf15[t] * d->fir[(d->firPos + 15 - t) % 15];
            d->firPos = (uint8_t)((d->firPos + 1) % 15);
            v = acc >> 15;
        }
        if (v > 32767) v = 32767; else if (v < -32767) v = -32767;
        uint8_t mi = d->mIdx, si = d->sIdx;
        int32_t p[4];
        p[0] = (v * cosLut40[mi]) >> 14;
        p[1] = (v * cosLut40[(mi + 30u) % 40u]) >> 14;
        p[2] = (v * cosLut40[si]) >> 14;
        p[3] = (v * cosLut40[(si + 30u) % 40u]) >> 14;
        d->mIdx = (uint8_t)((mi + 6u) % 40u);
        d->sIdx = (uint8_t)((si + 11u) % 40u);
        uint8_t wp = d->winPos;
        for (int c = 0; c < 4; c++) { d->acc[c] += p[c] - d->win[c][wp]; d->win[c][wp] = p[c]; }
        d->winPos = (uint8_t)((wp + 1u) % D2_WIN);
        uint32_t mA = isqrt64((uint64_t)((int64_t)d->acc[0] * d->acc[0] + (int64_t)d->acc[1] * d->acc[1]));
        uint32_t sA = isqrt64((uint64_t)((int64_t)d->acc[2] * d->acc[2] + (int64_t)d->acc[3] * d->acc[3]));
        int32_t mN, sN;
        if (d->opts & OPT_AGC) {
            /* envolvente pico: ataque rápido (1/4), caída lenta (1/1024) */
            if ((int32_t)mA > d->markPk) d->markPk += ((int32_t)mA - d->markPk) >> 2;
            else d->markPk -= d->markPk >> 10;
            if ((int32_t)sA > d->spacePk) d->spacePk += ((int32_t)sA - d->spacePk) >> 2;
            else d->spacePk -= d->spacePk >> 10;
            if (d->markPk < 16) d->markPk = 16;
            if (d->spacePk < 16) d->spacePk = 16;
            mN = (int32_t)(((int64_t)mA << 8) / d->markPk);
            sN = (int32_t)(((int64_t)sA << 8) / d->spacePk);
        } else {
            mN = (int32_t)mA; sN = (int32_t)sA;
        }
        d->nsamp++;
        for (int i = 0; i < d->nslice; i++) {
            int32_t soft;
            if (d->opts & OPT_AGC)
                soft = mN - sN + sliceBias[i];
            else {
                /* twist por slicer como el firmware: 0.5x..4x en energía */
                static const int32_t g[D2_MAX_SLICERS] = { 256, 128, 192, 384, 640, 1024, 1536, 2048 };
                soft = (int32_t)(((int64_t)mN * mN * 256 > (int64_t)sN * sN * g[i]) ? 1 : -1);
            }
            slicerStep(d, &d->sl[i], soft);
        }
    }
}
