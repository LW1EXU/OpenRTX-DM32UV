/*
 * SPDX-FileCopyrightText: Copyright 2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 *
 * The firmware's D-STAR vocoder on the PC, for tests/dstar/banco.py:
 *   dstar_cli enc in.raw out.ambe    8 kHz 16-bit PCM -> 9-byte voice frames
 *   dstar_cli dec in.ambe out.raw    and back (an "AMBE" file header is skipped)
 *   dstar_cli dump in.ambe           a line per frame: pitch index, period * 4,
 *                                    voiced 500 Hz bands (bit mask), gain index
 */
#include <stdio.h>
#include <string.h>

#include "dstar_fec.h"
#include "dstar_vocoder.c" /* its tables and unpack_fields() are static */

int main(int argc, char **argv)
{
    static dstar_vocoder_t voc;
    int16_t pcm[DSTAR_PCM_FRAME];
    uint8_t frame[DSTAR_VOICE_BYTES], bits[DSTAR_AMBE_BITS];
    bool dump = (argc == 3) && (strcmp(argv[1], "dump") == 0);

    if (!dump && (argc != 4)) {
        fprintf(stderr, "usage: dstar_cli enc|dec in out | dstar_cli dump in\n");
        return 2;
    }
    FILE *in = fopen(argv[2], "rb");
    FILE *out = dump ? stdout : fopen(argv[3], "wb");
    if ((in == NULL) || (out == NULL)) {
        fprintf(stderr, "cannot open files\n");
        return 1;
    }
    dstar_vocoder_init(&voc);

    if (strcmp(argv[1], "enc") == 0) {
        while (fread(pcm, sizeof(int16_t), DSTAR_PCM_FRAME, in) == DSTAR_PCM_FRAME) {
            dstar_vocoder_encode(&voc, pcm, bits);
            dstar_fec_encode(bits, frame);
            fwrite(frame, 1, sizeof(frame), out);
        }
    } else {
        char magic[4];
        if ((fread(magic, 1, 4, in) != 4) || (memcmp(magic, "AMBE", 4) != 0))
            rewind(in);
        while (fread(frame, 1, sizeof(frame), in) == sizeof(frame)) {
            int errs;
            bool ok = dstar_fec_decode(frame, bits, &errs);
            if (dump) {
                uint16_t b[9];
                unsigned bands = 0u;
                unpack_fields(bits, b);
                for (unsigned k = 0; k < 8u; ++k)
                    bands |= (unsigned)voicing[b[1]][k] << k;
                printf("%u %u %u %u\n", b[0], (b[0] < sizeof(period4) / sizeof(period4[0])) ? period4[b[0]] : 0u, bands, b[2]);
            } else {
                dstar_vocoder_decode(&voc, ok ? bits : NULL, pcm);
                fwrite(pcm, sizeof(int16_t), DSTAR_PCM_FRAME, out);
            }
        }
    }
    fclose(in);
    return (fclose(out) == 0) ? 0 : 1;
}
