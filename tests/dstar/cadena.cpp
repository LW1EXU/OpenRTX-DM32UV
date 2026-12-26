/*
 * SPDX-FileCopyrightText: Copyright 2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 *
 * A whole D-STAR transmission on the PC, for tests/dstar/banco.py:
 *   cadena mic.raw salida.ambe [ruido]
 *
 * mic.raw (8 kHz 16-bit, as the codec ADC gives it) goes through the firmware's
 * own TX worker thread (DC blocker, AGC, vocoder, FEC), framing and GMSK
 * modulator; noise is added to the discriminator signal (its RMS as a
 * percentage of the signal's) and the firmware's receiver turns it back into
 * voice frames. Not covered: the radio chips and the RF path themselves.
 */
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <random>
#include <semaphore.h>
#include <vector>

#include "core/audio_path.h"
#include "core/audio_stream.h"
#include "interfaces/delays.h"
#include "dstar_codec_worker.h"
#include "dstar_gmsk.h"
#include "dstar_proto.h"
#include "dstar_vocoder.h"

static FILE *mic;
static sem_t want, done;
static stream_sample_t block[DSTAR_PCM_FRAME];
static bool ended = false;

/* The audio API the worker uses: the "microphone" gives a block when asked */
extern "C" {
enum PathStatus audioPath_getStatus(const pathId) { return PATH_OPEN; }
streamId audioStream_start(const pathId, stream_sample_t *const, const size_t,
                           const uint32_t, const uint8_t) { return 1; }
void audioStream_terminate(const streamId) { sem_post(&want); }
stream_sample_t *outputStream_getIdleBuffer(const streamId) { return nullptr; }
bool outputStream_sync(const streamId, const bool) { return false; }
long long getTick() { return 0; }

dataBlock_t inputStream_getData(streamId)
{
    static bool first = true;
    if (!first)
        sem_post(&done); /* the previous block has been encoded and queued */
    first = false;
    sem_wait(&want);
    if (fread(block, sizeof(int16_t), DSTAR_PCM_FRAME, mic) != DSTAR_PCM_FRAME) {
        ended = true;
        sem_post(&done);
        return { nullptr, 0 };
    }
    return { block, DSTAR_PCM_FRAME };
}
}

int main(int argc, char **argv)
{
    if (argc < 3) {
        fprintf(stderr, "usage: cadena mic.raw salida.ambe [ruido %%]\n");
        return 2;
    }
    mic = fopen(argv[1], "rb");
    FILE *out = fopen(argv[2], "wb");
    double noise = (argc > 3) ? atof(argv[3]) / 100.0 : 0.0;
    if ((mic == nullptr) || (out == nullptr))
        return 1;
    sem_init(&want, 0, 0);
    sem_init(&done, 0, 0);

    std::vector<uint8_t> air;
    size_t bits = 0;
    auto append = [&](const uint8_t *p, size_t n) {
        for (size_t i = 0; i < n; ++i, ++bits) {
            if ((bits & 7u) == 0u)
                air.push_back(0u);
            if ((p[i >> 3] >> (i & 7u)) & 1u)
                air[bits >> 3] |= static_cast<uint8_t>(1u << (bits & 7u));
        }
    };

    dstar_header_t hdr{};
    dstar_pad_field(hdr.rpt1, 8, "", "DIRECT  ");
    dstar_pad_field(hdr.rpt2, 8, "", "DIRECT  ");
    dstar_pad_field(hdr.ur, 8, "CQCQCQ", "CQCQCQ  ");
    dstar_pad_field(hdr.my1, 8, "N0CALL", "N0CALL  ");
    dstar_pad_field(hdr.my2, 4, "TEST", "TEST");
    uint8_t open[DSTAR_OPEN_BYTES];
    dstar_build_open_burst(&hdr, open);
    append(open, DSTAR_OPEN_BITS);

    dstar_slow_tx_t slowTx;
    dstar_slow_tx_init(&slowTx, &hdr, "BANCO");
    if (!dstar_worker_startTx(0, true, 0u))
        return 1;
    size_t sent = 0;
    for (;;) {
        uint8_t voice[DSTAR_VOICE_BYTES], slow[DSTAR_SLOW_BYTES], dv[DSTAR_FRAME_BYTES], seq = 0;
        sem_post(&want);
        sem_wait(&done);
        if (ended || !dstar_worker_popTxVoice(voice))
            break;
        dstar_slow_tx_next(&slowTx, slow, &seq);
        dstar_dv_frame_encode(dv, voice, slow, seq);
        append(dv, DSTAR_FRAME_BITS);
        sent++;
    }
    dstar_worker_stop();
    append(dstar_eot_pattern, DSTAR_EOT_BITS);

    std::vector<int16_t> bb(bits * 5 / 3 + 512, 0);
    size_t n = dstar_gmsk_mod_bytes(air.data(), bits, false, bb.data(), bb.size());
    double power = 0.0;
    for (size_t i = 0; i < n; ++i)
        power += static_cast<double>(bb[i]) * bb[i];
    std::mt19937 rng(1);
    std::normal_distribution<double> gauss(0.0, noise * std::sqrt(power / n) / 2.0);
    for (size_t i = 0; i < n; ++i) {
        double v = bb[i] / 2.0 + ((noise > 0.0) ? gauss(rng) : 0.0);
        bb[i] = static_cast<int16_t>(std::fmax(-32768.0, std::fmin(32767.0, v)));
    }

    struct Rx { FILE *out; size_t frames; long errs; } rx = { out, 0, 0 };
    dstar_gmsk_cb_t cb{};
    cb.onCallStart = [](const dstar_header_t *, bool, void *) {};
    cb.onLateHeader = [](const dstar_header_t *, void *) {};
    cb.onMessage = [](const char *, void *) {};
    cb.onCallEnd = [](void *) {};
    cb.onVoiceFrame = [](const uint8_t *v, void *ctx) {
        auto *r = static_cast<Rx *>(ctx);
        uint8_t b[DSTAR_AMBE_BITS];
        int e = 0;
        if (dstar_fec_decode(v, b, &e))
            r->errs += e;
        else
            r->errs += 8;
        fwrite(v, 1, DSTAR_VOICE_BYTES, r->out);
        r->frames++;
    };
    static dstar_gmsk_rx_t demod;
    dstar_gmsk_rx_init(&demod, &cb, &rx);
    int16_t lead[320] = { 0 };
    dstar_gmsk_rx_feed(&demod, lead, 320u);
    dstar_gmsk_rx_feed(&demod, bb.data(), n);
    dstar_gmsk_rx_feed(&demod, lead, 320u);
    fclose(out);
    printf("%zu %zu %ld\n", sent, rx.frames, rx.errs);
    return 0;
}
