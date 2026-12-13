/*
 * SPDX-FileCopyrightText: Copyright 2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 *
 * M17 soft-decision demodulator for HR_C7000 targets (CONFIG_M17_HW_DEMODULATOR):
 * Reads 8 kHz flat discriminator samples from hrc7000_dm32_afrx_read() and runs
 * M17::SoftDemod8k (Catmull-Rom 5/3 interpolation, least-squares sync fit,
 * decision-directed 4-level re-leveling, and 3-tap ISI equalizer) to emit
 * normalized 192-symbol soft frames directly into FrameDecoder::decodeSoftFrame().
 */
#include "protocols/M17/Demodulator.hpp"
#include "protocols/M17/SoftDemod8k.hpp"
#include "drivers/baseband/hrc7000_dm32.h"
#include "drivers/baseband/afcap_diag.h"

using namespace M17;

namespace
{
static SoftDemod8k demod8k;
static constexpr size_t FRAME_Q_CAP = 4u;
static soft_frame_t softQ[FRAME_Q_CAP];
static frame_t hardQ[FRAME_Q_CAP];
static size_t qHead = 0u;
static size_t qTail = 0u;

static void pushDecodedFrame(const soft_frame_t &sf, const frame_t &hf)
{
    if ((qHead - qTail) < FRAME_Q_CAP) {
        size_t idx = qHead & (FRAME_Q_CAP - 1u);
        softQ[idx] = sf;
        hardQ[idx] = hf;
        qHead++;
    }
}
} // namespace

Demodulator::Demodulator() : locked(false), sampling(false)
{
    readyFrame.fill(0);
    readySoftFrame.fill(0);
}

Demodulator::~Demodulator()
{
    terminate();
}

void Demodulator::init()
{
    demod8k.reset();
    qHead = 0u;
    qTail = 0u;
    locked = false;
    sampling = false;
}

void Demodulator::terminate()
{
    stopBasebandSampling();
    locked = false;
}

void Demodulator::startBasebandSampling()
{
    demod8k.reset();
    qHead = 0u;
    qTail = 0u;
    locked = false;
    hrc7000_dm32_afrx_start();
    sampling = true;
}

void Demodulator::stopBasebandSampling()
{
    if (sampling) {
        hrc7000_dm32_afrx_stop();
        sampling = false;
    }
    locked = false;
    qHead = 0u;
    qTail = 0u;
}

const frame_t &Demodulator::getFrame()
{
    return readyFrame;
}

const std::array<int8_t, FRAME_SYMBOLS> &Demodulator::getSoftFrame()
{
    return readySoftFrame;
}

void Demodulator::sample(int16_t rawSample, bool invertPhase)
{
    demod8k.feed(&rawSample, 1u, invertPhase, pushDecodedFrame);
    locked = demod8k.isLocked();
}

bool Demodulator::update(const bool invertPhase)
{
    if (!sampling)
        return false;

    /* Drain any queued frame from the previous 32 ms half first */
    if (qTail != qHead) {
        size_t idx = qTail & (FRAME_Q_CAP - 1u);
        readySoftFrame = softQ[idx];
        readyFrame = hardQ[idx];
        qTail++;
        locked = demod8k.isLocked() || (qTail != qHead);
        return true;
    }

    int16_t buf[256];
    size_t n = hrc7000_dm32_afrx_read(buf, 256u, 35u);
    if (n == 0u) {
        locked = demod8k.isLocked();
        return false;
    }

    demod8k.feed(buf, n, invertPhase, pushDecodedFrame);
    afcap_push(buf, n);
    {
        static bool wasLocked = false;
        bool nowLocked = demod8k.isLocked();
        if (nowLocked && !wasLocked)
            afcap_arm('M', 1500u);
        wasLocked = nowLocked;
    }
    afcap_service();

    if (qTail != qHead) {
        size_t idx = qTail & (FRAME_Q_CAP - 1u);
        readySoftFrame = softQ[idx];
        readyFrame = hardQ[idx];
        qTail++;
        locked = true;
        return true;
    }

    locked = demod8k.isLocked();
    return false;
}

bool Demodulator::isLocked()
{
    return locked;
}
