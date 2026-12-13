/*
 * SPDX-License-Identifier: GPL-3.0-or-later
 *
 * Captura de diagnóstico AF (ver afcap_diag.h). Solo con DM32UV_DIAG_AFCAP.
 */
#include "drivers/baseband/afcap_diag.h"

#if defined(DM32UV_DIAG_AFCAP)
#include "drivers/baseband/hrc7000_dm32.h"
#include "interfaces/delays.h"

extern "C" void dm32_dbg_putc(char c); /* UART0 por polling, bytes crudos */

#define AFCAP_N 16000u

static int16_t buf[AFCAP_N];
static uint32_t pos = 0u;
static uint32_t fill = 0u;
static long long rateT0 = -1;
static uint32_t rateN = 0u;
static uint32_t dropsAtT0 = 0u;
static long long dueMs = -1;
static long long lastDumpMs = -100000;
static char armedMode = '?';
static uint32_t cnt[3] = { 0u, 0u, 0u };

static void putU32(uint32_t v)
{
    for (int i = 0; i < 4; ++i)
        dm32_dbg_putc((char)(uint8_t)(v >> (8 * i)));
}

static void putStr(const char *s)
{
    while (*s)
        dm32_dbg_putc(*s++);
}

extern "C" void afcap_push(const int16_t *pcm, size_t n)
{
    /* La tasa se mide desde 500 ms después del último volcado, cuando ya se
     * vació la cola acumulada mientras la UART estaba ocupada. */
    long long now = getTick();
    if (rateT0 < 0 && (now - lastDumpMs) >= 500) {
        rateT0 = now;
        rateN = 0u;
        dropsAtT0 = hrc7000_dm32_afrx_drops();
    } else if (rateT0 >= 0) {
        rateN += (uint32_t)n;
    }
    for (size_t i = 0; i < n; ++i) {
        buf[pos] = pcm[i];
        pos = (pos + 1u) % AFCAP_N;
    }
    fill = (fill + n > AFCAP_N) ? AFCAP_N : (fill + (uint32_t)n);
}

extern "C" void afcap_arm(char mode, uint32_t postMs)
{
    long long now = getTick();
    if (dueMs >= 0 || (now - lastDumpMs) < 3000)
        return;
    armedMode = mode;
    dueMs = now + (long long)postMs;
}

extern "C" void afcap_setCounters(uint32_t c1, uint32_t c2, uint32_t c3)
{
    cnt[0] = c1;
    cnt[1] = c2;
    cnt[2] = c3;
}

static void putDec(uint32_t v)
{
    char t[11]; int n = 0;
    do { t[n++] = (char)('0' + v % 10u); v /= 10u; } while (v && n < 10);
    while (n) dm32_dbg_putc(t[--n]);
}

extern "C" void afcap_txReport(char mode)
{
    uint32_t sy = 0, us = 0, ue = 0;
    hrc7000_dm32_fmtx_stats(&sy, &us, &ue);
    putStr("\nTXSTAT ");
    dm32_dbg_putc(mode);
    putStr(" sym="); putDec(sy);
    putStr(" relleno="); putDec(us);
    putStr(" vaciados="); putDec(ue);
    putStr("\n");
}

extern "C" void afcap_service(void)
{
    if (dueMs < 0 || getTick() < dueMs || fill == 0u)
        return;
    long long dt = getTick() - rateT0;
    putStr("\nAFCAP2");
    dm32_dbg_putc(armedMode);
    putU32(fill);
    putU32((uint32_t)dt);
    putU32(rateN);
    putU32(hrc7000_dm32_afrx_drops() - dropsAtT0);
    putU32(cnt[0]);
    putU32(cnt[1]);
    putU32(cnt[2]);
    uint32_t start = (pos + AFCAP_N - fill) % AFCAP_N;
    for (uint32_t i = 0; i < fill; ++i) {
        uint16_t v = (uint16_t)buf[(start + i) % AFCAP_N];
        dm32_dbg_putc((char)(uint8_t)v);
        dm32_dbg_putc((char)(uint8_t)(v >> 8));
    }
    putStr("FIN\n");
    fill = 0u;
    rateT0 = -1;
    dueMs = -1;
    lastDumpMs = getTick();
}
#endif
