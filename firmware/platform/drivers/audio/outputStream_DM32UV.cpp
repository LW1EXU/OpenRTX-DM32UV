/*
 * SPDX-FileCopyrightText: Copyright 2026 OpenRTX Contributors
 * SPDX-FileCopyrightText: Copyright 2026 The RadioFoundry Authors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 *
 * OpenRTX audio output-stream driver for the Baofeng DM-32UV (SINK_SPK):
 * CPU PCM -> HR_C7000 prompt FIFO (0x16000980) -> internal codec DAC -> speaker.
 *
 * RadioFoundry hardware-dm32.md 9 / modem-hrc7000.md 8.4:
 * The prompt FIFO accepts 32 signed 16-bit LE samples per push while
 * AUDIO_CONTROL[31] (RING_FULL) is clear, after a ~500 us settle interval so
 * the write never collides with the half currently playing out.
 */
#include "interfaces/audio.h"
#include "interfaces/delays.h"
#include "drivers/baseband/hrc7000_dm32.h"
#include "core/threads.h"
#include "registers.h"
#include <errno.h>
#include <pthread.h>
#include <string.h>
#include <miosix.h>

using namespace miosix;

/* HR_C7000 prompt FIFO holds 32 bytes (16 signed 16-bit LE samples) per block.
 * Feeding one 16-sample block per 1 ms tick (= 2x real time, gated by RING_FULL)
 * guarantees we never overrun the late RING_FULL flag (eliminates voice rasp/pops). */
#define PROMPT_CHUNK 16u

namespace
{

struct PlayState {
    struct streamCtx *ctx;
    volatile uint8_t idleHalf;   /* half owned by producer (0 or 1) */
    volatile uint8_t syncReady;  /* consumer may proceed */
    volatile uint8_t stopReq;
    volatile uint8_t haltReq;
    bool threadRunning;
    pthread_t thread;
    pthread_mutex_t mtx;
    pthread_cond_t cond;
};

PlayState pst = {
    nullptr, 0, 0, 0, 0, false, 0, PTHREAD_MUTEX_INITIALIZER,
    PTHREAD_COND_INITIALIZER,
};

void pushPromptChunk(const int16_t *samples)
{
    /* Bounded wait (60 ms max, or 20 ms during graceful stop) so playThreadFunc
     * can never hang forever if AUDIO_CONTROL_RING_PLAY is cleared externally. */
    uint32_t waited = 0u;
    while ((SOCSYS->AUDIO_CONTROL & AUDIO_CONTROL_RING_FULL) != 0u) {
        if (pst.haltReq != 0u)
            return;
        if ((pst.stopReq != 0u) && (waited >= 20u))
            return;
        if (++waited >= 60u)
            return;
        Thread::sleep(1);
    }
    if (pst.haltReq != 0u)
        return;

    volatile uint8_t *fifo = MODEM_PROMPT_FIFO;
    for (uint32_t i = 0; i < PROMPT_CHUNK; ++i) {
        uint16_t v = static_cast<uint16_t>(samples[i]);
        fifo[2u * i] = static_cast<uint8_t>(v);
        fifo[2u * i + 1u] = static_cast<uint8_t>(v >> 8);
    }
    /* Pace to 1 block per 1 ms tick so RING_FULL always reflects the push */
    Thread::sleep(1);
}

void *playThreadFunc(void *)
{
    struct streamCtx *ctx = pst.ctx;
    const size_t halfLen = ctx->bufSize / 2u;

    /* Prime with one silent chunk so ring playback starts smoothly */
    int16_t zeros[PROMPT_CHUNK];
    memset(zeros, 0, sizeof(zeros));
    hrc7000_dm32_audio_bits(AUDIO_CONTROL_RING_PLAY, AUDIO_CONTROL_FM_PLAY);
    pushPromptChunk(zeros);

    uint8_t playHalf = 0u;
    while (pst.haltReq == 0u) {
        const stream_sample_t *src = ctx->buffer + (playHalf * halfLen);
        for (size_t off = 0; (off + PROMPT_CHUNK) <= halfLen; off += PROMPT_CHUNK) {
            if (pst.haltReq != 0u)
                break;
            pushPromptChunk(src + off);
        }

        if (pst.haltReq != 0u)
            break;

        pthread_mutex_lock(&pst.mtx);
        playHalf ^= 1u;
        pst.idleHalf = playHalf ^ 1u;
        pst.syncReady = 1u;
        pthread_cond_broadcast(&pst.cond);
        bool stopNow = (pst.stopReq != 0u);
        pthread_mutex_unlock(&pst.mtx);

        if (stopNow)
            break;
    }

    hrc7000_dm32_audio_bits(0u, AUDIO_CONTROL_RING_PLAY);

    pthread_mutex_lock(&pst.mtx);
    ctx->running = 0;
    pst.syncReady = 1u;
    pthread_cond_broadcast(&pst.cond);
    pthread_mutex_unlock(&pst.mtx);

    return nullptr;
}

} // namespace

static int dm32spk_start(const uint8_t instance, const void *config,
                         struct streamCtx *ctx)
{
    (void)instance;
    (void)config;

    if ((ctx == NULL) || (ctx->running != 0) || (ctx->buffer == NULL))
        return -EINVAL;
    if (ctx->bufMode != BUF_CIRC_DOUBLE)
        return -EINVAL;
    if (ctx->sampleRate != 8000u)
        return -EINVAL;
    if (((ctx->bufSize / 2u) % PROMPT_CHUNK) != 0u)
        return -EINVAL;

    pthread_mutex_lock(&pst.mtx);
    if (pst.threadRunning || (pst.ctx != nullptr)) {
        pthread_mutex_unlock(&pst.mtx);
        return -EBUSY;
    }

    ctx->priv = &pst;
    ctx->running = 1;
    pst.ctx = ctx;
    pst.idleHalf = 1u;
    pst.syncReady = 0u;
    pst.stopReq = 0u;
    pst.haltReq = 0u;

    pthread_attr_t attr;
    struct sched_param param;
    pthread_attr_init(&attr);
    pthread_attr_setstacksize(&attr, 1536);
    param.sched_priority = THREAD_PRIO_RT;
    pthread_attr_setschedparam(&attr, &param);

    int ret = pthread_create(&pst.thread, &attr, playThreadFunc, NULL);
    pthread_attr_destroy(&attr);
    if (ret != 0) {
        ctx->running = 0;
        pst.ctx = nullptr;
        pthread_mutex_unlock(&pst.mtx);
        return -ENOMEM;
    }
    pst.threadRunning = true;
    pthread_mutex_unlock(&pst.mtx);
    return 0;
}

static int dm32spk_data(struct streamCtx *ctx, stream_sample_t **buf)
{
    const size_t half = ctx->bufSize / 2u;
    *buf = ctx->buffer + (pst.idleHalf * half);
    return (int)half;
}

static int dm32spk_sync(struct streamCtx *ctx, uint8_t dirty)
{
    (void)dirty;
    pthread_mutex_lock(&pst.mtx);
    while ((pst.syncReady == 0u) && (ctx->running != 0))
        pthread_cond_wait(&pst.cond, &pst.mtx);

    int ret = (ctx->running != 0) ? 0 : -1;
    pst.syncReady = 0u;
    pthread_mutex_unlock(&pst.mtx);
    return ret;
}

static void dm32spk_join(struct streamCtx *ctx, bool immediate)
{
    if (ctx == NULL)
        return;

    pthread_mutex_lock(&pst.mtx);
    if (!pst.threadRunning || (pst.ctx != ctx)) {
        pthread_mutex_unlock(&pst.mtx);
        return;
    }
    pst.stopReq = 1u;
    if (immediate)
        pst.haltReq = 1u;
    /* Claim ownership of thread join atomically so concurrent stop/terminate
     * callers can never double-join the same pthread_t. */
    pst.threadRunning = false;
    pthread_t th = pst.thread;
    pthread_cond_broadcast(&pst.cond);
    pthread_mutex_unlock(&pst.mtx);

    pthread_join(th, NULL);

    pthread_mutex_lock(&pst.mtx);
    if (pst.ctx == ctx)
        pst.ctx = nullptr;
    pthread_cond_broadcast(&pst.cond);
    pthread_mutex_unlock(&pst.mtx);
}

static void dm32spk_stop(struct streamCtx *ctx)
{
    dm32spk_join(ctx, false);
}

static void dm32spk_terminate(struct streamCtx *ctx)
{
    dm32spk_join(ctx, true);
}

#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wpedantic"
extern "C" const struct audioDriver dm32uv_spk_audio_driver = {
    .start = dm32spk_start,
    .data = dm32spk_data,
    .sync = dm32spk_sync,
    .stop = dm32spk_stop,
    .terminate = dm32spk_terminate,
};
#pragma GCC diagnostic pop
