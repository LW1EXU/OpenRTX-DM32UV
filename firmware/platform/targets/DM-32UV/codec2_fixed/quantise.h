/*
 * SPDX-FileCopyrightText: Copyright 2026 OpenRTX Contributors
 * SPDX-License-Identifier: LGPL-2.1-only
 *
 * Gray-coded bitstream pack/unpack matching Codec 2's pack.c (MSB-first).
 */
#ifndef QUANTISE_H
#define QUANTISE_H

#include <stdint.h>

static inline void pack(unsigned char *bitArray, unsigned int *bitIndex,
                        int index, unsigned int indexWidth)
{
    unsigned int field = (unsigned int)index;
    field = (field >> 1) ^ field;
    unsigned int b = *bitIndex;
    for (unsigned int i = 0; i < indexWidth; i++) {
        unsigned int bit = (field >> (indexWidth - 1u - i)) & 1u;
        if (bit)
            bitArray[b >> 3] |= (unsigned char)(1u << (7u - (b & 7u)));
        else
            bitArray[b >> 3] &= (unsigned char)~(1u << (7u - (b & 7u)));
        b++;
    }
    *bitIndex = b;
}

static inline int unpack(const unsigned char *bitArray, unsigned int *bitIndex,
                         unsigned int indexWidth)
{
    unsigned int b = *bitIndex;
    unsigned int field = 0;
    for (unsigned int i = 0; i < indexWidth; i++) {
        field = (field << 1) | ((bitArray[b >> 3] >> (7u - (b & 7u))) & 1u);
        b++;
    }
    *bitIndex = b;
    unsigned int t = field ^ (field >> 8);
    t ^= (t >> 4);
    t ^= (t >> 2);
    t ^= (t >> 1);
    return (int)t;
}

#endif /* QUANTISE_H */
