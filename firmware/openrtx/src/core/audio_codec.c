/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 * 
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include "core/audio_stream.h"
#include "core/audio_codec.h"
#include <pthread.h>
#include "core/threads.h"
// codec2 system library has a weird include prefix
#if defined(PLATFORM_LINUX) && __has_include(<codec2/codec2.h>)
#include <codec2/codec2.h>
#else
#include "codec2.h"
#endif
#include <stdlib.h>
#include <string.h>
#include <stdio.h>
#include <errno.h>
#include "core/dsp.h"
#include "hwconfig.h"

#define BUF_SIZE 16
#define CODEC2_FRAME_SAMPLES 160 /* Samples per codec2 3200-mode frame */
#define DMA_BUF_SAMPLES (CODEC2_FRAME_SAMPLES * 2) /* Double-buffered DMA */
#define RX_PREBUFFER_FRAMES 2 /* Absorb 32/64 ms AF RX chunk jitter */

#ifndef CONFIG_MIC_GAIN
#define CONFIG_MIC_GAIN 1
#endif

#ifndef CONFIG_MIC_OVERSAMPLE
#define CONFIG_MIC_OVERSAMPLE 1
#endif

static pathId audioPath;

static uint8_t initCnt = 0;
static volatile bool running;
static volatile bool reqStop;
static volatile streamId activeStream = -1;
static bool threadJoinable = false;
static pthread_t codecThread;
static pthread_attr_t codecAttr;
static pthread_mutex_t data_mutex = PTHREAD_MUTEX_INITIALIZER;
static pthread_mutex_t init_mutex = PTHREAD_MUTEX_INITIALIZER;
static pthread_cond_t wakeup_cond = PTHREAD_COND_INITIALIZER;

static uint8_t readPos;
static uint8_t writePos;
static uint8_t numElements;
static uint64_t dataBuffer[BUF_SIZE];

#if defined(PLATFORM_HD2) || defined(PLATFORM_DM32UV)
// Creating the codec2 state takes about 0.6 s on the HD2. Done at every PTT,
// the first speech block is that late and the transmission starts with a gap
// and with filler frames. Create it once, when the mode starts, and share it
// between the encoder and the decoder: they never run at the same time.
static struct CODEC2 *sharedCodec2;

static struct CODEC2 *codecAcquire(void)
{
    if (sharedCodec2 == NULL)
        sharedCodec2 = codec2_create(CODEC2_MODE_3200);

    return sharedCodec2;
}

static void codecRelease(struct CODEC2 *codec2)
{
    (void)codec2;
}
#else
static struct CODEC2 *codecAcquire(void)
{
    return codec2_create(CODEC2_MODE_3200);
}

static void codecRelease(struct CODEC2 *codec2)
{
    codec2_destroy(codec2);
}
#endif

static void *encodeFunc(void *arg);
static void *decodeFunc(void *arg);
static bool startThread(const pathId path, void *(*func)(void *));
static void stopThreadLocked();

void codec_init()
{
    pthread_mutex_lock(&init_mutex);
    uint8_t prevCnt = initCnt;
    initCnt += 1;
    if (prevCnt == 0) {
        running = false;
        reqStop = false;
        activeStream = -1;
        threadJoinable = false;
        readPos = 0;
        writePos = 0;
        numElements = 0;
    }
    pthread_mutex_unlock(&init_mutex);

#if defined(PLATFORM_HD2) || defined(PLATFORM_DM32UV)
    codecAcquire();
#endif
}

void codec_terminate()
{
    pthread_mutex_lock(&init_mutex);
    if (initCnt == 0) {
        pthread_mutex_unlock(&init_mutex);
        return;
    }
    initCnt -= 1;
    if (initCnt > 0) {
        pthread_mutex_unlock(&init_mutex);
        return;
    }
    if (running || threadJoinable)
        stopThreadLocked();
    pthread_mutex_unlock(&init_mutex);

#if defined(PLATFORM_HD2) || defined(PLATFORM_DM32UV)
    codec2_destroy(sharedCodec2);
    sharedCodec2 = NULL;
#endif
}

bool codec_startEncode(const pathId path)
{
    return startThread(path, encodeFunc);
}

bool codec_startDecode(const pathId path)
{
    return startThread(path, decodeFunc);
}

void codec_stop(const pathId path)
{
    pthread_mutex_lock(&init_mutex);
    if ((running == false && !threadJoinable) || (audioPath != path)) {
        pthread_mutex_unlock(&init_mutex);
        return;
    }
    stopThreadLocked();
    pthread_mutex_unlock(&init_mutex);
}

bool codec_running()
{
    return running;
}

int codec_popFrame(uint8_t *frame, const bool blocking)
{
    if (running == false)
        return -EPERM;

    uint64_t element;

    // No data available and non-blocking call: just return false.
    if ((numElements == 0) && (blocking == false))
        return -EAGAIN;

    // Blocking call: wait until some data is pushed or codec stops
    pthread_mutex_lock(&data_mutex);
    while ((numElements == 0) && running && !reqStop) {
        pthread_cond_wait(&wakeup_cond, &data_mutex);
    }
    if (numElements == 0) {
        pthread_mutex_unlock(&data_mutex);
        return -EPERM;
    }

    element = dataBuffer[readPos];
    readPos = (readPos + 1) % BUF_SIZE;
    numElements -= 1;
    pthread_mutex_unlock(&data_mutex);

    // Do memcpy after mutex unlock to reduce execution time spent inside the
    // critical section
    memcpy(frame, &element, 8);

    return 0;
}

int codec_pushFrame(const uint8_t *frame, const bool blocking)
{
    if (running == false)
        return -EPERM;

    // Copy data to a temporary variable before mutex lock to reduce execution
    // time spent inside the critical section
    uint64_t element;
    memcpy(&element, frame, 8);

    // No space available and non-blocking call: return
    if ((numElements >= BUF_SIZE) && (blocking == false))
        return -EAGAIN;

    // Blocking call: wait until there is some free space or codec stops
    pthread_mutex_lock(&data_mutex);
    while ((numElements >= BUF_SIZE) && running && !reqStop) {
        pthread_cond_wait(&wakeup_cond, &data_mutex);
    }
    if (numElements >= BUF_SIZE) {
        pthread_mutex_unlock(&data_mutex);
        return -EPERM;
    }

    // There is free space, push data into the queue
    dataBuffer[writePos] = element;
    writePos = (writePos + 1) % BUF_SIZE;
    numElements += 1;

    pthread_mutex_unlock(&data_mutex);
    return 0;
}

static void *encodeFunc(void *arg)
{
    streamId iStream;
    pathId iPath = *((pathId *)arg);
    struct CODEC2 *codec2;
    struct dcBlock dcBlock;
    struct decimatorState decimator;

    // Allocate on the heap, as the stack isn't big enough for oversampling
    // above 2 or so.
    stream_sample_t *adcBuf = malloc(DMA_BUF_SAMPLES * CONFIG_MIC_OVERSAMPLE
                                     * sizeof(stream_sample_t));
    if (adcBuf == NULL)
        goto exit;

    iStream = audioStream_start(iPath, adcBuf,
                                DMA_BUF_SAMPLES * CONFIG_MIC_OVERSAMPLE,
                                8000 * CONFIG_MIC_OVERSAMPLE,
                                STREAM_INPUT | BUF_CIRC_DOUBLE);
    if (iStream < 0)
        goto exit;

    pthread_mutex_lock(&init_mutex);
    activeStream = iStream;
    bool stopEarly = reqStop;
    pthread_mutex_unlock(&init_mutex);
    if (stopEarly)
        goto stop_stream;

    dsp_resetState(dcBlock);
    dsp_resetState(decimator);
    codec2 = codecAcquire();

    while (reqStop == false) {
        // Invalid audio path, quit
        if (audioPath_getStatus(iPath) != PATH_OPEN)
            break;

        dataBlock_t audio = inputStream_getData(iStream);
        if (audio.data == NULL || audio.len == 0)
            break;

        // Each inputStream_getData call returns exactly
        // CODEC2_FRAME_SAMPLES * CONFIG_MIC_OVERSAMPLE raw samples
        // (one half of the double-buffered DMA transfer).  Decimate
        // by averaging each group of CONFIG_MIC_OVERSAMPLE samples.
        size_t outIdx = 0;
        for (size_t i = 0; i < audio.len; i++) {
            int16_t sample = audio.data[i];

#if CONFIG_MIC_OVERSAMPLE > 1
            if (!dsp_decimator(&decimator, &sample, CONFIG_MIC_OVERSAMPLE))
                continue;
#endif

            sample = dsp_dcBlockFilter(&dcBlock, sample);
            int32_t scaled = (int32_t)sample * CONFIG_MIC_GAIN;
            if (scaled > 32767)
                scaled = 32767;
            else if (scaled < -32768)
                scaled = -32768;
            audio.data[outIdx++] = (int16_t)scaled;
        }

        // CODEC2 encodes 160 speech samples (20 ms), into 8 bytes: here we
        // write the new encoded data into a buffer of 16 bytes, writing the
        // first half and then the second one, sequentially.
        // Data ready flag is rised once all the 16 bytes contain new data.
        uint64_t frame = 0;
        codec2_encode(codec2, ((uint8_t *)&frame), audio.data);

        pthread_mutex_lock(&data_mutex);

        // If buffer is full erase the oldest frame
        if (numElements >= BUF_SIZE) {
            readPos = (readPos + 1) % BUF_SIZE;
        }

        dataBuffer[writePos] = frame;
        writePos = (writePos + 1) % BUF_SIZE;

        if (numElements == 0)
            pthread_cond_signal(&wakeup_cond);

        if (numElements < BUF_SIZE)
            numElements += 1;

        pthread_mutex_unlock(&data_mutex);
    }

    codecRelease(codec2);

stop_stream:
    {
        pthread_mutex_lock(&init_mutex);
        streamId sid = activeStream;
        activeStream = -1;
        pthread_mutex_unlock(&init_mutex);
        if (sid >= 0)
            audioStream_terminate(sid);
    }

exit:
    free(adcBuf);

    // Atomically coordinate detach vs pthread_join under init_mutex so
    // stopThreadLocked() can never join an already-detached thread.
    pthread_mutex_lock(&init_mutex);
    if (threadJoinable && (reqStop == false)) {
        pthread_detach(pthread_self());
        threadJoinable = false;
    }
    running = false;
    pthread_mutex_unlock(&init_mutex);
    return NULL;
}

#ifdef PLATFORM_DM32UV
static int16_t codecSoftLimit(int32_t x)
{
    if (x > 24000) {
        int32_t ex = x - 24000;
        x = 24000 + (ex * 8000) / (ex + 8000);
    } else if (x < -24000) {
        int32_t ex = -x - 24000;
        x = -(24000 + (ex * 8000) / (ex + 8000));
    }
    if (x > 32767) return 32767;
    if (x < -32768) return -32768;
    return (int16_t)x;
}
#endif

static void *decodeFunc(void *arg)
{
    streamId oStream;
    pathId oPath = *((pathId *)arg);
    int16_t audioBuf[DMA_BUF_SAMPLES];
    int16_t lastGoodBuf[CODEC2_FRAME_SAMPLES];
    struct CODEC2 *codec2;
    bool prebuffered = false;
    uint8_t underrunDecay = 0;

    // Open output stream
    memset(audioBuf, 0x00, DMA_BUF_SAMPLES * sizeof(stream_sample_t));
    memset(lastGoodBuf, 0x00, sizeof(lastGoodBuf));
    oStream = audioStream_start(oPath, audioBuf, DMA_BUF_SAMPLES, 8000,
                                STREAM_OUTPUT | BUF_CIRC_DOUBLE);
    if (oStream < 0) {
        pthread_mutex_lock(&init_mutex);
        if (threadJoinable && (reqStop == false)) {
            pthread_detach(pthread_self());
            threadJoinable = false;
        }
        running = false;
        pthread_mutex_unlock(&init_mutex);
        return NULL;
    }

    pthread_mutex_lock(&init_mutex);
    activeStream = oStream;
    bool stopEarly = reqStop;
    pthread_mutex_unlock(&init_mutex);

    codec2 = codecAcquire();

    // Ensure that thread start is correctly synchronized with the output
    // stream to avoid having the decode function writing in a memory area
    // being read at the same time by the output stream system causing cracking
    // noises at speaker output. Behaviour observed on both Module17 and MD-UV380
    if (!stopEarly)
        outputStream_sync(oStream, false);

    while (!stopEarly && (reqStop == false)) {
        // Invalid path, quit
        if (audioPath_getStatus(oPath) != PATH_OPEN)
            break;

        // Try popping data from the queue
        uint64_t frame = 0;
        bool newData = false;

        pthread_mutex_lock(&data_mutex);

        if (!prebuffered) {
            if (numElements >= RX_PREBUFFER_FRAMES)
                prebuffered = true;
        }

        if (prebuffered && (numElements != 0)) {
            frame = dataBuffer[readPos];
            readPos = (readPos + 1) % BUF_SIZE;
            if (numElements >= BUF_SIZE)
                pthread_cond_signal(&wakeup_cond);

            numElements -= 1;
            newData = true;
        }

        pthread_mutex_unlock(&data_mutex);

        stream_sample_t *outBuf = outputStream_getIdleBuffer(oStream);
        if (outBuf == NULL)
            break;

        if (newData) {
            codec2_decode(codec2, outBuf, ((uint8_t *)&frame));
            underrunDecay = 0;

#ifdef PLATFORM_MD3x0
            // Bump up volume a little bit, as on MD3x0 is quite low
            for (size_t i = 0; i < CODEC2_FRAME_SAMPLES; i++)
                outBuf[i] *= 2;
#elif defined(PLATFORM_DM32UV)
            // Gentle +2 dB soft-limited makeup gain for clean speaker loudness
            for (size_t i = 0; i < CODEC2_FRAME_SAMPLES; i++)
                outBuf[i] = codecSoftLimit(((int32_t)outBuf[i] * 5) >> 2);
#endif
            memcpy(lastGoodBuf, outBuf, sizeof(lastGoodBuf));
        } else if (prebuffered && (underrunDecay < 2u)) {
            // Smoothly decay previous frame on rare single-frame jitter instead of hard zero gap
            underrunDecay++;
            for (size_t i = 0; i < CODEC2_FRAME_SAMPLES; i++) {
                lastGoodBuf[i] = (int16_t)(lastGoodBuf[i] >> 1);
                outBuf[i] = lastGoodBuf[i];
            }
        } else {
            memset(outBuf, 0x00, CODEC2_FRAME_SAMPLES * sizeof(int16_t));
            if (underrunDecay >= 2u)
                prebuffered = false;
        }

        if (!outputStream_sync(oStream, true))
            break;
    }

    // Stop stream (if not already terminated by stopThreadLocked) and release codec
    {
        pthread_mutex_lock(&init_mutex);
        streamId sid = activeStream;
        activeStream = -1;
        pthread_mutex_unlock(&init_mutex);
        if (sid >= 0)
            audioStream_stop(sid);
    }
    codecRelease(codec2);

    pthread_mutex_lock(&init_mutex);
    if (threadJoinable && (reqStop == false)) {
        pthread_detach(pthread_self());
        threadJoinable = false;
    }
    running = false;
    pthread_mutex_unlock(&init_mutex);
    return NULL;
}

static bool startThread(const pathId path, void *(*func)(void *))
{
    // Bad incoming path
    if (audioPath_getStatus(path) != PATH_OPEN)
        return false;

    // Handle access contention when starting the codec thread to ensure that
    // only one call at a time can effectively start the thread.
    pthread_mutex_lock(&init_mutex);
    if (running || threadJoinable) {
        // Same path as before, path open, codec already running: all good.
        if (running && (path == audioPath)) {
            pthread_mutex_unlock(&init_mutex);
            return true;
        }

        // New path takes over the current one only if it has an higher priority
        // or the current one is closed/suspended.
        pathInfo_t newPath = audioPath_getInfo(path);
        pathInfo_t curPath = audioPath_getInfo(audioPath);
        if (running && (curPath.status == PATH_OPEN) && (curPath.prio >= newPath.prio)) {
            pthread_mutex_unlock(&init_mutex);
            return false;
        } else {
            stopThreadLocked();
        }
    }

    running = true;
    threadJoinable = true;
    activeStream = -1;
    audioPath = path;
    readPos = 0;
    writePos = 0;
    numElements = 0;
    reqStop = false;

    pthread_attr_init(&codecAttr);

#if defined(_MIOSIX)
    // Set stack size of CODEC2 thread to 16kB.
    pthread_attr_setstacksize(&codecAttr, CODEC2_THREAD_STKSIZE);

    // Set priority of CODEC2 thread to THREAD_PRIO_HIGH.
    struct sched_param param;
    param.sched_priority = THREAD_PRIO_HIGH;
    pthread_attr_setschedparam(&codecAttr, &param);
#elif defined(__ZEPHYR__)
    // Allocate and set the stack for CODEC2 thread
    void *codec_thread_stack = malloc(CODEC2_THREAD_STKSIZE * sizeof(uint8_t));
    pthread_attr_setstack(&codecAttr, codec_thread_stack,
                          CODEC2_THREAD_STKSIZE);
#endif

    // Start thread
    int ret = pthread_create(&codecThread, &codecAttr, func, &audioPath);
    if (ret != 0) {
        running = false;
        threadJoinable = false;
    }
    bool started = running;
    pthread_mutex_unlock(&init_mutex);

    return started;
}

static void stopThreadLocked()
{
    reqStop = true;
    pthread_mutex_lock(&data_mutex);
    pthread_cond_broadcast(&wakeup_cond);
    pthread_mutex_unlock(&data_mutex);

    bool doJoin = threadJoinable;
    pthread_t th = codecThread;
    threadJoinable = false;
    streamId sid = activeStream;
    activeStream = -1;

    pthread_mutex_unlock(&init_mutex);

    /* Terminate active input/output stream first so encodeFunc/decodeFunc
     * wakes immediately from hd2mic_sync / dm32spk_sync instead of deadlocking. */
    if (sid >= 0)
        audioStream_terminate(sid);
    if (doJoin)
        pthread_join(th, NULL);

    pthread_mutex_lock(&init_mutex);
    running = false;

#ifdef __ZEPHYR__
    void *addr;
    size_t size;

    pthread_attr_getstack(&codecAttr, &addr, &size);
    free(addr);
#endif
}
