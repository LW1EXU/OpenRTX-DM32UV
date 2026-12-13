/*
 * SPDX-FileCopyrightText: Copyright 2026 OpenRTX Contributors
 * SPDX-License-Identifier: LGPL-2.1-only
 *
 * Minimal Codec 2 API header (mode 3200 only) backed by the pure fixed-point
 * codec2_fixed_3200 implementation for HR_C7000 / CK803S targets without FPU.
 */
#ifndef CODEC2_H
#define CODEC2_H

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define CODEC2_MODE_3200 0

struct CODEC2;

struct CODEC2 *codec2_create(int mode);
void codec2_destroy(struct CODEC2 *codec2_state);
void codec2_encode(struct CODEC2 *codec2_state, unsigned char *bits,
                   short speech_in[]);
void codec2_decode(struct CODEC2 *codec2_state, short speech_out[],
                   const unsigned char *bits);

static inline int codec2_samples_per_frame(struct CODEC2 *codec2_state)
{
    (void)codec2_state;
    return 160;
}

static inline int codec2_bits_per_frame(struct CODEC2 *codec2_state)
{
    (void)codec2_state;
    return 64;
}

#ifdef __cplusplus
}
#endif

#endif /* CODEC2_H */
