/*
 * SPDX-FileCopyrightText: Copyright 2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 *
 * Decoupled D-STAR AMBE-2400 worker thread (THREAD_PRIO_HIGH = 2).
 * Keeps heavy vocoder DSP and blocking audio stream I/O completely off
 * rtx_thread (THREAD_PRIO_RT = 3) so UI and power-off never freeze.
 */
#ifndef DSTAR_CODEC_WORKER_H
#define DSTAR_CODEC_WORKER_H

#include <stdbool.h>
#include <stdint.h>
#include "core/audio_path.h"
#include "dstar_fec.h"

#ifdef __cplusplus
extern "C" {
#endif

/* Start RX decode worker: pops 9-byte on-air voice frames pushed by rtx_thread,
 * runs FEC + AMBE-2400 decode + PLC, and streams PCM to speaker audioPath. */
bool dstar_worker_startRx(pathId audioPath, bool agcOpt);

/* Start TX encode worker: captures 8 kHz mic PCM from audioPath, runs HPF+AGC
 * + AMBE-2400 encode + FEC, and pushes 9-byte on-air frames for rtx_thread. */
bool dstar_worker_startTx(pathId audioPath, bool agcOpt, uint16_t benchToneHz);

/* Stop active worker cleanly (bounded join, terminates audio stream first). */
void dstar_worker_stop(void);

/* Non-blocking queue interface called from rtx_thread (never blocks RT thread). */
bool dstar_worker_pushRxVoice(const uint8_t voice[DSTAR_VOICE_BYTES]);
bool dstar_worker_popTxVoice(uint8_t voice[DSTAR_VOICE_BYTES]);

/* Runtime diagnostics (FEC error counters & last frame CPU time in us). */
void dstar_worker_getStats(uint32_t *frames, uint32_t *fecFail,
                           uint32_t *errBits, uint32_t *maxUs);
void dstar_worker_resetStats(void);

#ifdef __cplusplus
}
#endif

#endif /* DSTAR_CODEC_WORKER_H */
