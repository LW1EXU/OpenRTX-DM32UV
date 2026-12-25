/*
 * SPDX-FileCopyrightText: Copyright 2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 *
 * Dedicated D-STAR AMBE-2400 worker thread (mirrors OpenRTX audio_codec.c
 * architecture for Codec2/M17: THREAD_PRIO_HIGH = 2, bounded waits, clean
 * stream-first shutdown to eliminate rtx_thread CPU starvation).
 */
#include "dstar_codec_worker.h"
#include "dstar_fec.h"
#include "dstar_vocoder.h"
#include "core/audio_stream.h"
#include "core/dsp.h"
#include "core/threads.h"
#include "interfaces/delays.h"
#include <pthread.h>
#include <stdlib.h>
#include <string.h>

#define DSTAR_Q_SIZE     16u
#define DSTAR_DMA_SAMPS  (DSTAR_PCM_FRAME * 2u)
#define DSTAR_WORKER_STK 12288u

typedef enum {
    WORKER_IDLE = 0,
    WORKER_RX,
    WORKER_TX,
} worker_mode_t;

static pthread_mutex_t ctrlMtx = PTHREAD_MUTEX_INITIALIZER;
static pthread_mutex_t qMtx    = PTHREAD_MUTEX_INITIALIZER;
static pthread_t       workerThr;
static bool            workerJoinable = false;
static volatile bool   workerStop     = false;
static volatile streamId workerStream = -1;
static pathId          workerPath     = 0;
static worker_mode_t   workerMode     = WORKER_IDLE;
static bool            workerAgc      = true;
static uint16_t        workerToneHz   = 0u;

/* Single vocoder instance allocated lazily (reused between RX and TX) */
static dstar_vocoder_t *vocoder = nullptr;

/* Lock-protected 9-byte voice frame ring (RX: rtx->worker, TX: worker->rtx) */
static uint8_t  voiceQ[DSTAR_Q_SIZE][DSTAR_VOICE_BYTES];
static uint8_t  qRd = 0u;
static uint8_t  qWr = 0u;
static uint8_t  qCnt = 0u;

/* Diagnostics */
static volatile uint32_t stFrames  = 0u;
static volatile uint32_t stFecFail = 0u;
static volatile uint32_t stErrBits = 0u;
static volatile uint32_t stMaxUs   = 0u;

/* Bench microphone recorder: written by the TX worker only while it runs,
 * by the caller (rtx_thread) only while no worker is running */
static int16_t *micRec        = nullptr;
static size_t   micRecLen     = 0u;
static bool     micRecArmed   = false;
static bool     micRecEncode  = true;

static inline int16_t softLimit16(int32_t s)
{
    if (s > 24000) {
        s = 24000 + ((s - 24000) >> 2);
        if (s > 31500) s = 31500;
    } else if (s < -24000) {
        s = -24000 + ((s + 24000) >> 2);
        if (s < -31500) s = -31500;
    }
    return static_cast<int16_t>(s);
}

static int16_t benchSine(uint32_t phase)
{
    static const int16_t q[17] = {
        0, 882, 1756, 2610, 3444, 4248, 5000, 5704,
        6364, 6960, 7500, 7962, 8352, 8650, 8862, 8964, 9000
    };
    uint32_t i = (phase >> 26) & 63u;
    uint32_t k = i & 15u;
    switch (i >> 4) {
        case 0:  return q[k];
        case 1:  return q[16u - k];
        case 2:  return static_cast<int16_t>(-q[k]);
        default: return static_cast<int16_t>(-q[16u - k]);
    }
}

static void *rxWorkerFunc(void *)
{
    stream_sample_t *dmaBuf = static_cast<stream_sample_t *>(
        calloc(DSTAR_DMA_SAMPS, sizeof(stream_sample_t)));
    if (dmaBuf == nullptr)
        return nullptr;

    streamId sid = audioStream_start(
        workerPath, dmaBuf, DSTAR_DMA_SAMPS, 8000u,
        static_cast<uint8_t>(STREAM_OUTPUT) | static_cast<uint8_t>(BUF_CIRC_DOUBLE));
    if (sid < 0) {
        free(dmaBuf);
        return nullptr;
    }

    pthread_mutex_lock(&ctrlMtx);
    workerStream = sid;
    bool earlyStop = workerStop;
    pthread_mutex_unlock(&ctrlMtx);

    dstar_vocoder_init(vocoder);
    bool prebuffered = false;
    uint8_t emptyRuns = 0u;

    if (!earlyStop)
        outputStream_sync(sid, false);

    while (!earlyStop && !workerStop) {
        if (audioPath_getStatus(workerPath) != PATH_OPEN)
            break;

        uint8_t frame[DSTAR_VOICE_BYTES];
        bool haveFrame = false;

        pthread_mutex_lock(&qMtx);
        if (!prebuffered && qCnt >= 2u)
            prebuffered = true;
        if (prebuffered && qCnt > 0u) {
            memcpy(frame, voiceQ[qRd], DSTAR_VOICE_BYTES);
            qRd = static_cast<uint8_t>((qRd + 1u) % DSTAR_Q_SIZE);
            qCnt--;
            haveFrame = true;
        }
        pthread_mutex_unlock(&qMtx);

        stream_sample_t *dst = outputStream_getIdleBuffer(sid);
        if (dst == nullptr)
            break;

        if (haveFrame) {
            emptyRuns = 0u;
            uint8_t ambeBits[DSTAR_AMBE_BITS];
            int errs = -1;
            bool ok = dstar_fec_decode(frame, ambeBits, &errs);
            stFrames = stFrames + 1u;
            if (!ok)
                stFecFail = stFecFail + 1u;
            else
                stErrBits = stErrBits + static_cast<uint32_t>(errs);

            if (ok || workerAgc)
                dstar_vocoder_decode(vocoder, ok ? ambeBits : nullptr, dst);
            else
                memset(dst, 0, DSTAR_PCM_FRAME * sizeof(int16_t));
        } else if (prebuffered && emptyRuns < 3u) {
            /* Brief jitter gap: invoke smooth PLC instead of hard silence click */
            emptyRuns++;
            dstar_vocoder_decode(vocoder, nullptr, dst);
        } else {
            memset(dst, 0, DSTAR_PCM_FRAME * sizeof(int16_t));
            if (emptyRuns >= 3u)
                prebuffered = false;
        }

        if (!outputStream_sync(sid, true))
            break;
    }

    pthread_mutex_lock(&ctrlMtx);
    streamId cur = workerStream;
    workerStream = -1;
    pthread_mutex_unlock(&ctrlMtx);
    if (cur >= 0)
        audioStream_terminate(cur);

    free(dmaBuf);
    return nullptr;
}

static void *txWorkerFunc(void *)
{
    stream_sample_t *dmaBuf = static_cast<stream_sample_t *>(
        calloc(DSTAR_DMA_SAMPS, sizeof(stream_sample_t)));
    if (dmaBuf == nullptr)
        return nullptr;

    streamId sid = audioStream_start(
        workerPath, dmaBuf, DSTAR_DMA_SAMPS, 8000u,
        static_cast<uint8_t>(STREAM_INPUT) | static_cast<uint8_t>(BUF_CIRC_DOUBLE));
    if (sid < 0) {
        free(dmaBuf);
        return nullptr;
    }

    pthread_mutex_lock(&ctrlMtx);
    workerStream = sid;
    bool earlyStop = workerStop;
    pthread_mutex_unlock(&ctrlMtx);

    dstar_vocoder_init(vocoder);
    struct dcBlock dcBlk;
    dsp_resetState(dcBlk);
    int32_t hpfPrevX = 0;
    int32_t hpfPrevY = 0;
    int32_t emphPrev = 0;
    uint16_t agcGainQ8 = 1024u;
    int32_t agcPrevQ8 = 1024;
    uint32_t tonePhase = 0u;
    uint32_t micFrames = 0u;

    while (!earlyStop && !workerStop) {
        if (audioPath_getStatus(workerPath) != PATH_OPEN)
            break;

        dataBlock_t mic = inputStream_getData(sid);
        if (mic.data == nullptr || mic.len < DSTAR_PCM_FRAME)
            break;

        /* The microphone carries a DC offset (~2500 counts) and its ADC still
         * settles for the first ~150 ms: start the filter on the first sample
         * and keep that transient away from the AGC. */
        if (micFrames == 0u)
            dcBlk.prevIn = static_cast<int32_t>(mic.data[0]) << 15;
        if (micRecArmed && (micRecLen + DSTAR_PCM_FRAME <= DSTAR_MIC_REC_SAMPS)) {
            memcpy(micRec + micRecLen, mic.data, DSTAR_PCM_FRAME * sizeof(int16_t));
            micRecLen += DSTAR_PCM_FRAME;
        }
        const bool settling = (micFrames < 8u);
        if (settling)
            micFrames++;

        int16_t pcm[DSTAR_PCM_FRAME];
        if (workerToneHz != 0u) {
            uint32_t step = static_cast<uint32_t>(
                (static_cast<uint64_t>(workerToneHz) << 32) / 8000u);
            for (size_t i = 0; i < DSTAR_PCM_FRAME; ++i) {
                pcm[i] = benchSine(tonePhase);
                tonePhase += step;
            }
        } else if (workerAgc) {
            int32_t raw[DSTAR_PCM_FRAME];
            int32_t peak = 0;
            uint64_t sumSq = 0u;
            for (size_t i = 0; i < DSTAR_PCM_FRAME; ++i) {
                int32_t x = dsp_dcBlockFilter(&dcBlk, mic.data[i]);
                /* ~79 Hz voice HPF removes DC/wind rumble while preserving male F0 (95-160 Hz) */
                int32_t y = ((hpfPrevY + x - hpfPrevX) * 241) >> 8;
                hpfPrevX = x;
                hpfPrevY = y;
                /* Treble lift, y[n] - 0.9 y[n-1]: D-STAR radios send speech this
                 * way and it sounds muffled on them without it. The curve comes
                 * from one voice coded by an IC-705 and through our microphone. */
                int32_t e = y - ((emphPrev * 230) >> 8);
                emphPrev = y;
                raw[i] = e;
                int32_t a = (e < 0) ? -e : e;
                if (a > peak) peak = a;
                sumSq += static_cast<uint64_t>(a) * static_cast<uint64_t>(a);
            }
            /* Fast integer RMS of current 20 ms mic frame */
            uint32_t meanSq = static_cast<uint32_t>(sumSq / DSTAR_PCM_FRAME);
            uint32_t rms = 0u;
            uint32_t bit = 1u << 14;
            while (bit > 0u) {
                uint32_t t = rms | bit;
                if (t * t <= meanSq)
                    rms = t;
                bit >>= 1;
            }
            /* Target: speech RMS ~3400, plus a peak guard <= 15000 */
            int32_t outRms  = (static_cast<int32_t>(rms) * static_cast<int32_t>(agcGainQ8)) >> 8;
            int32_t outPeak = (peak * static_cast<int32_t>(agcGainQ8)) >> 8;
            if (settling) {
                /* hold the gain */
            } else if ((outRms > 4200) || (outPeak > 16000)) {
                uint32_t tgtRms = (rms > 0u) ? ((3400u * 256u) / rms) : 2048u;
                uint32_t tgtPk  = (peak > 0) ? ((13500u * 256u) / static_cast<uint32_t>(peak)) : 2048u;
                uint32_t tgt = (tgtRms < tgtPk) ? tgtRms : tgtPk;
                if (tgt < 96u)  tgt = 96u;
                if (tgt > 2048u) tgt = 2048u;
                agcGainQ8 = static_cast<uint16_t>((agcGainQ8 + tgt) >> 1);
            } else if ((rms > 80u) && (outRms < 2800) && (outPeak < 12000)) {
                uint16_t nxt = static_cast<uint16_t>(agcGainQ8 + 28u);
                if (nxt > 2048u) nxt = 2048u;
                agcGainQ8 = nxt;
            }
            /* Glide to the new gain: a step every 20 ms is heard as roughness */
            const int32_t glide = static_cast<int32_t>(agcGainQ8) - agcPrevQ8;
            for (size_t i = 0; i < DSTAR_PCM_FRAME; ++i) {
                int32_t g = agcPrevQ8 + (glide * static_cast<int32_t>(i))
                                            / static_cast<int32_t>(DSTAR_PCM_FRAME);
                pcm[i] = softLimit16((raw[i] * g) >> 8);
            }
            agcPrevQ8 = static_cast<int32_t>(agcGainQ8);
        } else {
            for (size_t i = 0; i < DSTAR_PCM_FRAME; ++i) {
                int32_t s = dsp_dcBlockFilter(&dcBlk, mic.data[i]) * 2;
                pcm[i] = softLimit16(s);
            }
        }

        long long t0 = getTick();
        uint8_t ambeBits[DSTAR_AMBE_BITS];
        uint8_t voiceWire[DSTAR_VOICE_BYTES];
        if (micRecArmed && !micRecEncode) {
            memcpy(voiceWire, dstar_silence_frame, DSTAR_VOICE_BYTES);
        } else {
            dstar_vocoder_encode(vocoder, pcm, ambeBits);
            dstar_fec_encode(ambeBits, voiceWire);
        }
        uint32_t dtUs = static_cast<uint32_t>((getTick() - t0) * 1000LL);
        if (dtUs > stMaxUs)
            stMaxUs = dtUs;

        pthread_mutex_lock(&qMtx);
        if (qCnt >= DSTAR_Q_SIZE) {
            qRd = static_cast<uint8_t>((qRd + 1u) % DSTAR_Q_SIZE);
            qCnt--;
        }
        memcpy(voiceQ[qWr], voiceWire, DSTAR_VOICE_BYTES);
        qWr = static_cast<uint8_t>((qWr + 1u) % DSTAR_Q_SIZE);
        qCnt++;
        pthread_mutex_unlock(&qMtx);
    }

    pthread_mutex_lock(&ctrlMtx);
    streamId cur = workerStream;
    workerStream = -1;
    pthread_mutex_unlock(&ctrlMtx);
    if (cur >= 0)
        audioStream_terminate(cur);

    free(dmaBuf);
    return nullptr;
}

static bool startWorker(worker_mode_t mode, pathId path, bool agcOpt, uint16_t toneHz)
{
    dstar_worker_stop();

    if (audioPath_getStatus(path) != PATH_OPEN)
        return false;

    if (vocoder == nullptr) {
        vocoder = static_cast<dstar_vocoder_t *>(calloc(1, sizeof(dstar_vocoder_t)));
        if (vocoder == nullptr)
            return false;
    }

    pthread_mutex_lock(&qMtx);
    qRd = 0u;
    qWr = 0u;
    qCnt = 0u;
    pthread_mutex_unlock(&qMtx);

    pthread_mutex_lock(&ctrlMtx);
    workerMode   = mode;
    workerPath   = path;
    workerAgc    = agcOpt;
    workerToneHz = toneHz;
    workerStop   = false;
    workerStream = -1;

    pthread_attr_t attr;
    pthread_attr_init(&attr);
#if defined(_MIOSIX)
    pthread_attr_setstacksize(&attr, DSTAR_WORKER_STK);
    struct sched_param sp;
    sp.sched_priority = THREAD_PRIO_HIGH;
    pthread_attr_setschedparam(&attr, &sp);
#endif
    void *(*fn)(void *) = (mode == WORKER_RX) ? rxWorkerFunc : txWorkerFunc;
    int ret = pthread_create(&workerThr, &attr, fn, nullptr);
    pthread_attr_destroy(&attr);
    if (ret == 0)
        workerJoinable = true;
    else
        workerMode = WORKER_IDLE;
    pthread_mutex_unlock(&ctrlMtx);
    return (ret == 0);
}

extern "C" bool dstar_worker_startRx(pathId audioPath, bool agcOpt)
{
    return startWorker(WORKER_RX, audioPath, agcOpt, 0u);
}

extern "C" bool dstar_worker_startTx(pathId audioPath, bool agcOpt, uint16_t benchToneHz)
{
    return startWorker(WORKER_TX, audioPath, agcOpt, benchToneHz);
}

extern "C" void dstar_worker_stop(void)
{
    pthread_mutex_lock(&ctrlMtx);
    workerStop = true;
    streamId sid = workerStream;
    workerStream = -1;
    bool join = workerJoinable;
    pthread_t th = workerThr;
    workerJoinable = false;
    workerMode = WORKER_IDLE;
    pthread_mutex_unlock(&ctrlMtx);

    /* Unblock audioStream sync before joining thread */
    if (sid >= 0)
        audioStream_terminate(sid);
    if (join)
        pthread_join(th, nullptr);
    if (micRecLen > 0u)
        micRecArmed = false; /* one transmission per recording */
}

extern "C" bool dstar_worker_micRecArm(bool encode)
{
    if (workerJoinable)
        return false;
    if (micRec == nullptr)
        micRec = static_cast<int16_t *>(malloc(DSTAR_MIC_REC_SAMPS * sizeof(int16_t)));
    if (micRec == nullptr)
        return false;
    micRecLen    = 0u;
    micRecEncode = encode;
    micRecArmed  = true;
    return true;
}

extern "C" const int16_t *dstar_worker_micRecData(size_t *samples)
{
    bool ready = !workerJoinable && (micRec != nullptr) && (micRecLen > 0u);
    if (samples != nullptr)
        *samples = ready ? micRecLen : 0u;
    return ready ? micRec : nullptr;
}

extern "C" void dstar_worker_micRecFree(void)
{
    if (workerJoinable)
        return;
    free(micRec);
    micRec      = nullptr;
    micRecLen   = 0u;
    micRecArmed = false;
}

extern "C" bool dstar_worker_pushRxVoice(const uint8_t voice[DSTAR_VOICE_BYTES])
{
    pthread_mutex_lock(&qMtx);
    if (qCnt >= DSTAR_Q_SIZE) {
        qRd = static_cast<uint8_t>((qRd + 1u) % DSTAR_Q_SIZE);
        qCnt--;
    }
    memcpy(voiceQ[qWr], voice, DSTAR_VOICE_BYTES);
    qWr = static_cast<uint8_t>((qWr + 1u) % DSTAR_Q_SIZE);
    qCnt++;
    pthread_mutex_unlock(&qMtx);
    return true;
}

extern "C" bool dstar_worker_popTxVoice(uint8_t voice[DSTAR_VOICE_BYTES])
{
    bool ok = false;
    pthread_mutex_lock(&qMtx);
    if (qCnt > 0u) {
        memcpy(voice, voiceQ[qRd], DSTAR_VOICE_BYTES);
        qRd = static_cast<uint8_t>((qRd + 1u) % DSTAR_Q_SIZE);
        qCnt--;
        ok = true;
    }
    pthread_mutex_unlock(&qMtx);
    return ok;
}

extern "C" void dstar_worker_getStats(uint32_t *frames, uint32_t *fecFail,
                                      uint32_t *errBits, uint32_t *maxUs)
{
    if (frames)  *frames  = stFrames;
    if (fecFail) *fecFail = stFecFail;
    if (errBits) *errBits = stErrBits;
    if (maxUs)   *maxUs   = stMaxUs;
}

extern "C" void dstar_worker_resetStats(void)
{
    stFrames  = 0u;
    stFecFail = 0u;
    stErrBits = 0u;
    stMaxUs   = 0u;
}
