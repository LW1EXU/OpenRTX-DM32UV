/* SPDX-License-Identifier: GPL-3.0-or-later */
#ifndef DEMOD2_H
#define DEMOD2_H
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include "protocols/APRS/aprs.h"

#define OPT_BPF  1u
#define OPT_AGC  2u
#define OPT_PLL2 4u
#define OPT_FIX1 8u

#define D2_MAX_SLICERS 8
#define D2_MAXLEN 330u
#define D2_WIN 7u

typedef void (*d2_cb_t)(const aprsPacket_t *p, void *ctx);

typedef struct {
    uint32_t phase;
    uint8_t prev, lastTone, ones, lockCnt;
    bool inFrame;
    uint16_t bitCount;
    uint8_t buf[D2_MAXLEN + 2];
} d2_slicer_t;

typedef struct {
    uint32_t opts;
    int nslice;
    int32_t dc;
    int16_t fir[15];
    uint8_t firPos;
    uint8_t mIdx, sIdx, winPos;
    int32_t win[4][D2_WIN];
    int32_t acc[4];
    int32_t markPk, spacePk;
    d2_slicer_t sl[D2_MAX_SLICERS];
    uint32_t nsamp, lastSamp, flags, crcErr, decoded, fixed;
    uint16_t lastFcs;
    d2_cb_t cb;
    void *ctx;
} d2_t;

void d2_init(d2_t *d, uint32_t opts, int nslice, d2_cb_t cb, void *ctx);
void d2_feed(d2_t *d, const int16_t *x, size_t n);
#endif
