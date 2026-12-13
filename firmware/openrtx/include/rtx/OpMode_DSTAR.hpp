/*
 * SPDX-FileCopyrightText: Copyright 2026 OpenRTX Contributors
 * SPDX-License-Identifier: GPL-3.0-or-later
 *
 * Operating mode handler for D-Star DV (GMSK 4800 sym/s + AMBE 3600x2400).
 */
#ifndef OPMODE_DSTAR_H
#define OPMODE_DSTAR_H

#ifndef __cplusplus
#error This header is C++ only!
#endif

#include "core/audio_path.h"
#include "core/audio_stream.h"
#include "core/dsp.h"
#include "rtx/OpMode.hpp"
#include <cstdint>

class OpMode_DSTAR : public OpMode
{
public:
    OpMode_DSTAR();
    ~OpMode_DSTAR();

    void enable() override;
    void disable() override;
    void update(rtxStatus_t *const status, const bool newCfg) override;

    opmode getID() override
    {
        return OPMODE_DSTAR;
    }

    bool rxSquelchOpen() override
    {
        return callActive;
    }

private:
    struct Impl;

    void offState(rtxStatus_t *const status);
    void rxState(rtxStatus_t *const status);
    void txState(rtxStatus_t *const status);
    void stopRxAudio();
    void stopTxAudio();

    Impl *impl;
    bool startRx;
    bool startTx;
    bool callActive;
    pathId rxAudioPath;
    pathId txAudioPath;
    streamId rxStream;
    streamId txStream;
    struct dcBlock micDcBlock;
};

#endif /* OPMODE_DSTAR_H */
