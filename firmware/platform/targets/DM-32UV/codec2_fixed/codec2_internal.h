/*
 * SPDX-FileCopyrightText: Copyright 2026 OpenRTX Contributors
 * SPDX-License-Identifier: LGPL-2.1-only
 */
#ifndef CODEC2_INTERNAL_H
#define CODEC2_INTERNAL_H

#include <stdbool.h>
#include <stdint.h>

struct CODEC2 {
    int mode;
    int gray;
    int16_t fixed_sn[320];
    int16_t fixed_pitch;
    uint32_t fixed_rx_pitch;
    uint32_t fixed_rx_phase;
    uint32_t fixed_rx_rng;
    uint16_t fixed_rx_lsp[10];
    int16_t fixed_rx_tail[80];
    int16_t fixed_rx_energy;
    bool fixed_rx_voiced;
};

#endif /* CODEC2_INTERNAL_H */
