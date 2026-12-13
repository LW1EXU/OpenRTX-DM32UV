/*
 * SPDX-FileCopyrightText: Copyright 2026 OpenRTX Contributors
 * SPDX-License-Identifier: LGPL-2.1-only
 */
#include "codec2.h"
#include "codec2_fixed_3200.h"
#include <stdlib.h>
#include <string.h>

struct CODEC2 *codec2_create(int mode)
{
    if (mode != CODEC2_MODE_3200)
        return NULL;

    struct CODEC2 *c2 = (struct CODEC2 *)calloc(1, sizeof(struct CODEC2));
    if (c2 == NULL)
        return NULL;

    c2->mode = mode;
    c2->gray = 1;
    codec2_fixed_3200_init(c2);
    return c2;
}

void codec2_destroy(struct CODEC2 *c2)
{
    free(c2);
}

void codec2_encode(struct CODEC2 *c2, unsigned char *bits, short speech_in[])
{
    if (c2 == NULL)
        return;
    codec2_fixed_3200_encode(c2, bits, speech_in);
}

void codec2_decode(struct CODEC2 *c2, short speech_out[],
                   const unsigned char *bits)
{
    if (c2 == NULL)
        return;
    codec2_fixed_3200_decode(c2, speech_out, bits);
}
