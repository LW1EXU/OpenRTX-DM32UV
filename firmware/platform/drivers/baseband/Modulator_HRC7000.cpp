/*
 * SPDX-FileCopyrightText: Copyright 2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 *
 * M17 modulator for HR_C7000 targets (CONFIG_M17_HW_MODULATOR).
 *
 * - On DM-32UV: wideband 25 kHz FM-RAM polyphase RRC (alpha=0.5) driven by
 *   hardware IRQ 29 at 8 kHz (no extra refill thread).
 * - On HD2 (and other HR_C7000 targets): native HW 4FSK (fsk4Hrc7000).
 */

#include "protocols/M17/Modulator.hpp"
#include "interfaces/radio.h"

#ifdef PLATFORM_DM32UV

#include "drivers/baseband/hrc7000_dm32.h"

using namespace M17;

static constexpr size_t PREAMBLE_FRAMES = 4;   // 160 ms
static constexpr uint8_t PREAMBLE_BYTE = 0x77; // +3, -3, +3, -3

static inline int8_t dibitToLevel(uint8_t dibit, bool invert)
{
    int8_t lvl = 1;
    switch (dibit & 3u) {
        case 0u: lvl = 1;  break; // 00 -> +1
        case 1u: lvl = 3;  break; // 01 -> +3
        case 2u: lvl = -1; break; // 10 -> -1
        default: lvl = -3; break; // 11 -> -3
    }
    return invert ? static_cast<int8_t>(-lvl) : lvl;
}

Modulator::Modulator()
{
}

Modulator::~Modulator()
{
    terminate();
}

void Modulator::init()
{
    txRunning = false;
    invPhase = false;
}

void Modulator::terminate()
{
    if (txRunning == false)
        return;

    hrc7000_dm32_m17_stop();
    txRunning = false;
}

bool Modulator::start()
{
    if (txRunning)
        return true;

    if (radio_getStatus() != TX)
        return false;

    if (!hrc7000_dm32_m17_is_active())
        return false;

    txRunning = true;
    return true;
}

void Modulator::sendPreamble()
{
    frame_t preamble;
    preamble.fill(PREAMBLE_BYTE);

    for (size_t i = 0; i < PREAMBLE_FRAMES; i++)
        sendFrame(preamble);
}

void Modulator::sendFrame(const frame_t &frame)
{
    if (txRunning == false)
        return;

    int8_t syms[FRAME_SYMBOLS];
    size_t idx = 0;
    for (size_t i = 0; i < frame.size(); ++i) {
        uint8_t b = frame[i];
        syms[idx++] = dibitToLevel((b >> 6) & 3u, invPhase);
        syms[idx++] = dibitToLevel((b >> 4) & 3u, invPhase);
        syms[idx++] = dibitToLevel((b >> 2) & 3u, invPhase);
        syms[idx++] = dibitToLevel(b & 3u, invPhase);
    }
    hrc7000_dm32_m17_push_symbols(syms, FRAME_SYMBOLS);
}

void Modulator::stop()
{
    if (txRunning == false)
        return;

    hrc7000_dm32_m17_stop();
    txRunning = false;
}

void Modulator::invertPhase(const bool status)
{
    invPhase = status;
}

#else /* !PLATFORM_DM32UV: HD2 and other HR_C7000 targets */

#include "drivers/baseband/fsk4Hrc7000.h"
#include "core/threads.h"
#include <pthread.h>
#include <cstring>
#include <ctime>

using namespace M17;

static constexpr size_t BANK_BYTES = FSK4_HRC7000_BANK_BYTES;
static constexpr size_t FIFO_BYTES = 4 * FRAME_BYTES;
static constexpr size_t FIFO_HIGH_WATER = 3 * FRAME_BYTES;
static constexpr size_t PREAMBLE_FRAMES = 4;   // 160 ms
static constexpr uint8_t PREAMBLE_BYTE = 0x77; // +3, -3, +3, -3
static constexpr uint8_t PHASE_INVERT = 0xAA;  // flips the sign of each dibit
static constexpr size_t REFILL_STKSIZE = 1536;
static constexpr int64_t NS_PER_S = 1000000000LL;
static constexpr int64_t REFILL_PHASE_NS = 3000000LL;

static std::array<uint8_t, FIFO_BYTES> fifo;
static size_t fifoRead;
static size_t fifoCount;
static uint8_t phaseMask;
static bool stopRefill;
static int64_t startTime;
static pthread_t refillThread;
static pthread_mutex_t fifoMutex = PTHREAD_MUTEX_INITIALIZER;
static pthread_cond_t fifoCond = PTHREAD_COND_INITIALIZER;

static int64_t timeNs()
{
    struct timespec ts;

    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (static_cast<int64_t>(ts.tv_sec) * NS_PER_S) + ts.tv_nsec;
}

static void sleepUntil(const int64_t deadline)
{
    struct timespec ts;

    ts.tv_sec = deadline / NS_PER_S;
    ts.tv_nsec = deadline % NS_PER_S;
    clock_nanosleep(CLOCK_MONOTONIC, TIMER_ABSTIME, &ts, NULL);
}

static bool fifoPopBank(uint8_t *bank)
{
    pthread_mutex_lock(&fifoMutex);

    if (stopRefill) {
        pthread_mutex_unlock(&fifoMutex);
        return false;
    }

    size_t i = 0;
    for (; (i < BANK_BYTES) && (fifoCount > 0); i++) {
        bank[i] = fifo[fifoRead];
        fifoRead = (fifoRead + 1) % FIFO_BYTES;
        fifoCount -= 1;
    }

    for (; i < BANK_BYTES; i++)
        bank[i] = PREAMBLE_BYTE ^ phaseMask;

    pthread_cond_broadcast(&fifoCond);
    pthread_mutex_unlock(&fifoMutex);

    return true;
}

static void fifoPush(const uint8_t *data, const size_t len)
{
    pthread_mutex_lock(&fifoMutex);

    while ((fifoCount > FIFO_HIGH_WATER) && (stopRefill == false))
        pthread_cond_wait(&fifoCond, &fifoMutex);

    size_t pos = (fifoRead + fifoCount) % FIFO_BYTES;
    for (size_t i = 0; i < len; i++) {
        fifo[pos] = data[i] ^ phaseMask;
        pos = (pos + 1) % FIFO_BYTES;
    }

    fifoCount += len;
    pthread_mutex_unlock(&fifoMutex);
}

static void *refillFunc(void *arg)
{
    (void)arg;

    uint8_t bank[BANK_BYTES];
    uint8_t index = 0;

    for (int64_t n = 1;; n++) {
        sleepUntil(startTime + (n * FSK4_HRC7000_BANK_NS) + REFILL_PHASE_NS);

        if (fifoPopBank(bank) == false)
            break;

        fsk4Hrc7000_loadBank(index, bank);
        index ^= 1;
    }

    return NULL;
}

static void stopRefillThread()
{
    pthread_mutex_lock(&fifoMutex);
    stopRefill = true;
    pthread_cond_broadcast(&fifoCond);
    pthread_mutex_unlock(&fifoMutex);

    pthread_join(refillThread, NULL);
    fsk4Hrc7000_stop();
}

Modulator::Modulator()
{
}

Modulator::~Modulator()
{
    terminate();
}

void Modulator::init()
{
    txRunning = false;
    invPhase = false;
}

void Modulator::terminate()
{
    if (txRunning == false)
        return;

    stopRefillThread();
    txRunning = false;
}

bool Modulator::start()
{
    if (txRunning)
        return true;

    if (radio_getStatus() != TX)
        return false;

    phaseMask = invPhase ? PHASE_INVERT : 0;
    fifoRead = 0;
    fifoCount = 0;
    stopRefill = false;

    uint8_t bank[BANK_BYTES];
    memset(bank, PREAMBLE_BYTE ^ phaseMask, sizeof(bank));
    fsk4Hrc7000_loadBank(0, bank);
    fsk4Hrc7000_loadBank(1, bank);

    pthread_attr_t attr;
    struct sched_param param;
    param.sched_priority = THREAD_PRIO_RT;
    pthread_attr_init(&attr);
    pthread_attr_setstacksize(&attr, REFILL_STKSIZE);
    pthread_attr_setschedparam(&attr, &param);

    fsk4Hrc7000_start();
    startTime = timeNs();

    int ret = pthread_create(&refillThread, &attr, refillFunc, NULL);
    pthread_attr_destroy(&attr);
    if (ret != 0) {
        fsk4Hrc7000_stop();
        return false;
    }

    txRunning = true;
    return true;
}

void Modulator::sendPreamble()
{
    frame_t preamble;
    preamble.fill(PREAMBLE_BYTE);

    for (size_t i = 0; i < PREAMBLE_FRAMES; i++)
        sendFrame(preamble);
}

void Modulator::sendFrame(const frame_t &frame)
{
    if (txRunning == false)
        return;

    fifoPush(frame.data(), frame.size());
}

void Modulator::stop()
{
    if (txRunning == false)
        return;

    pthread_mutex_lock(&fifoMutex);
    while ((fifoCount > 0) && (stopRefill == false))
        pthread_cond_wait(&fifoCond, &fifoMutex);
    pthread_mutex_unlock(&fifoMutex);

    sleepUntil(timeNs() + (2 * FSK4_HRC7000_BANK_NS));

    stopRefillThread();
    txRunning = false;
}

void Modulator::invertPhase(const bool status)
{
    invPhase = status;
}

#endif /* PLATFORM_DM32UV */
