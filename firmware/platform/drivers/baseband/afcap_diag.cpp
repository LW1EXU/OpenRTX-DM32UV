/*
 * SPDX-License-Identifier: GPL-3.0-or-later
 *
 * Diagnóstico por UART0 (solo builds con DM32UV_DIAG_AFCAP): captura AF
 * (afcap_diag.h) y monitor del sistema (core/sysdiag.h).
 *
 * Toda la escritura por la UART la hace UN hilo de prioridad mínima (0): la
 * UART se maneja por polling (~87 us por byte) y un volcado de 32 KB tarda
 * ~2,8 s. Antes se hacía desde el hilo rtx (prioridad máxima) y congelaba la
 * UI y la radio durante todo el volcado. Ahora los hilos de radio solo marcan
 * pedidos; mientras se envía, la captura queda congelada.
 */
#include "drivers/baseband/afcap_diag.h"
#include "core/sysdiag.h"

#if defined(DM32UV_DIAG_AFCAP)
#include "drivers/baseband/hrc7000_dm32.h"
#include "interfaces/delays.h"
#include <pthread.h>
#include <sched.h>
#include <miosix.h>

extern "C" void dm32_dbg_putc(char c); /* UART0 por polling, bytes crudos */

#define AFCAP_N 16000u

/* --- captura AF --- */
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
static volatile bool frozen = false;     /* captura congelada: la envía el escritor */
static volatile bool dumpReq = false;
static uint32_t hdr[7];

/* --- TXSTAT pendiente --- */
static volatile bool txReq = false;
static char txMode;
static uint32_t txVals[3];

/* --- monitor del sistema --- */
static volatile long long uiLast = 0;
static volatile uint32_t uiMax = 0u, uiLate = 0u, uiRenderMax = 0u;
static volatile uint32_t evDrops = 0u, rtxMaxUs = 0u;
static volatile uint8_t noteMode = 0u, noteOp = 0u;
static volatile uint32_t idleChunks = 0u;
static volatile uint32_t idleChunkNs = 0u;   /* duración de un bloque sin interrupciones */
static volatile bool started = false;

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

static void putDec(uint32_t v)
{
    char t[11]; int n = 0;
    do { t[n++] = (char)('0' + v % 10u); v /= 10u; } while (v && n < 10);
    while (n) dm32_dbg_putc(t[--n]);
}

static void sendDump(void)
{
    putStr("\nAFCAP2");
    dm32_dbg_putc(armedMode);
    for (int i = 0; i < 7; ++i)
        putU32(hdr[i]);
    uint32_t start = (pos + AFCAP_N - fill) % AFCAP_N;
    for (uint32_t i = 0; i < fill; ++i) {
        uint16_t v = (uint16_t)buf[(start + i) % AFCAP_N];
        dm32_dbg_putc((char)(uint8_t)v);
        dm32_dbg_putc((char)(uint8_t)(v >> 8));
    }
    putStr("FIN\n");
}

static void sendReport(long long now, uint32_t windowMs, bool dumped)
{
    uint32_t chunks = idleChunks;
    idleChunks = 0u;
    uint64_t idleNs = (uint64_t)chunks * idleChunkNs;
    uint32_t idlePct = (uint32_t)((idleNs / 10000ull) / (windowMs ? windowMs : 1u));
    if (idlePct > 100u)
        idlePct = 100u;
    putStr("\nSYS t=");
    putDec((uint32_t)(now / 1000));
    putStr(" idle=");
    if (dumped) putStr("?"); else putDec(idlePct);
    putStr(" uiMax="); putDec(uiMax);
    putStr(" uiLate="); putDec(uiLate);
    putStr(" uiRender="); putDec(uiRenderMax);
    putStr(" evDrop="); putDec(evDrops);
    putStr(" rtxMax="); putDec(rtxMaxUs / 1000u);
    putStr(" mode="); putDec(noteMode);
    putStr(" op="); putDec(noteOp);
    putStr("\n");
    uiMax = 0u; uiLate = 0u; uiRenderMax = 0u; evDrops = 0u; rtxMaxUs = 0u;
}

/* Prioridad 0: mide la CPU libre. Un bloque fijo de trabajo; el más corto
 * observado es el que no fue interrumpido. */
static void *idleFunc(void *)
{
    for (;;) {
        long long t0 = miosix::getTime();
        for (volatile uint32_t i = 0; i < 2000u; i = i + 1u) { }
        uint32_t dt = (uint32_t)(miosix::getTime() - t0);
        if (idleChunkNs == 0u || dt < idleChunkNs)
            idleChunkNs = dt;
        idleChunks = idleChunks + 1u;
    }
    return nullptr;
}

/* Prioridad 0: único dueño de la UART */
static void *writerFunc(void *)
{
    long long nextReport = getTick() + 2000;
    long long lastReport = getTick();
    bool dumpedInWindow = false;
    for (;;) {
        sleepFor(0u, 20u);
        if (dumpReq) {
            sendDump();
            fill = 0u;
            rateT0 = -1;
            lastDumpMs = getTick();
            dumpReq = false;
            frozen = false;
            dumpedInWindow = true;
        }
        if (txReq) {
            putStr("\nTXSTAT ");
            dm32_dbg_putc(txMode);
            putStr(" sym="); putDec(txVals[0]);
            putStr(" relleno="); putDec(txVals[1]);
            putStr(" vaciados="); putDec(txVals[2]);
            putStr("\n");
            txReq = false;
        }
        long long now = getTick();
        if (now >= nextReport) {
            sendReport(now, (uint32_t)(now - lastReport), dumpedInWindow);
            dumpedInWindow = false;
            lastReport = now;
            nextReport = now + 2000;
        }
    }
    return nullptr;
}

static void startThread(void *(*fn)(void *), unsigned stack)
{
    pthread_attr_t attr;
    pthread_attr_init(&attr);
    pthread_attr_setstacksize(&attr, stack);
    struct sched_param p;
    p.sched_priority = 0;
    pthread_attr_setschedparam(&attr, &p);
    pthread_t th;
    if (pthread_create(&th, &attr, fn, nullptr) == 0)
        pthread_detach(th);
    pthread_attr_destroy(&attr);
}

extern "C" void sysdiag_start(void)
{
    if (started)
        return;
    started = true;
    startThread(writerFunc, 1536u);
    startThread(idleFunc, 512u);
}

/* --- API de captura AF (hilos de radio: sin E/S) --- */
extern "C" void afcap_push(const int16_t *pcm, size_t n)
{
    if (frozen)
        return;
    /* La tasa se mide desde 500 ms después del último volcado */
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
    if (frozen || dueMs >= 0 || (now - lastDumpMs) < 3000)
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

extern "C" void afcap_txReport(char mode)
{
    if (txReq)
        return;
    hrc7000_dm32_fmtx_stats(&txVals[0], &txVals[1], &txVals[2]);
    txMode = mode;
    txReq = true;
}

extern "C" void afcap_service(void)
{
    if (frozen || dueMs < 0 || getTick() < dueMs || fill == 0u)
        return;
    hdr[0] = fill;
    hdr[1] = (uint32_t)(getTick() - rateT0);
    hdr[2] = rateN;
    hdr[3] = hrc7000_dm32_afrx_drops() - dropsAtT0;
    hdr[4] = cnt[0];
    hdr[5] = cnt[1];
    hdr[6] = cnt[2];
    dueMs = -1;
    frozen = true;
    dumpReq = true;
}

/* --- monitor del sistema --- */
extern "C" void sysdiag_uiLoop(void)
{
    long long now = getTick();
    if (uiLast != 0) {
        uint32_t gap = (uint32_t)(now - uiLast);
        if (gap > uiMax)
            uiMax = gap;
        if (gap > 100u)
            uiLate = uiLate + 1u;
    }
    uiLast = now;
}

extern "C" void sysdiag_uiRender(uint32_t ms)
{
    if (ms > uiRenderMax)
        uiRenderMax = ms;
}

extern "C" void sysdiag_evDrop(void)
{
    evDrops = evDrops + 1u;
}

extern "C" void sysdiag_rtxLoop(uint32_t us)
{
    if (us > rtxMaxUs)
        rtxMaxUs = us;
}

extern "C" void sysdiag_note(uint8_t mode, uint8_t opStatus)
{
    noteMode = mode;
    noteOp = opStatus;
}

extern "C" void sysdiag_report(void)
{
}
#endif
