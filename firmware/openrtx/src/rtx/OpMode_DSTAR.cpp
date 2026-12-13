/*
 * SPDX-FileCopyrightText: Copyright 2026 OpenRTX Contributors
 * SPDX-FileCopyrightText: Copyright 2026 lyra XE1POC
 * SPDX-FileCopyrightText: Copyright 2026 The RadioFoundry Authors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 *
 * D-Star DV operating mode for OpenRTX (GMSK 4800 sym/s + fixed-point AMBE 2400).
 *
 * On DM-32UV:
 *  - RX reads 8 kHz discriminator samples via hrc7000_dm32_afrx_read(), runs
 *    air_softmodem (binary Gaussian 4800 sym/s) -> dstar_stream -> AMBE 2400
 *    decoder -> speaker PCM output stream.
 *  - TX captures 8 kHz mic PCM -> AMBE 2400 encoder -> dstar_frame_encode +
 *    slow data -> hrc7000_dm32_gmsk_push_bits() (HR_C7000 FM sample RAM).
 */
#include "rtx/OpMode_DSTAR.hpp"
#include "interfaces/audio.h"
#include "interfaces/delays.h"
#include "interfaces/platform.h"
#include "interfaces/radio.h"
#include "core/state.h"
#include <cstdlib>
#include <cstring>
#include <cstdio>

#ifdef PLATFORM_DM32UV
#include "drivers/baseband/hrc7000_dm32.h"
#endif

extern "C" {
#include "air/air_softmodem.h"
#include "dstar/ambe2400.h"
#include "dstar/ambe_wire.h"
#include "dstar/dv_frame.h"
#include "dstar/dv_stream.h"
}

/* --- Banco D-Star (órdenes por cable, ver rtx.cpp) -------------------------
 * Estadísticas de recepción acumuladas desde el último pedido "DS", y tono de
 * prueba que reemplaza al micrófono en TX. Solo contadores: nada de E/S aquí. */
struct DstarBench {
    uint32_t calls;        /* llamadas con cabecera decodificada */
    uint32_t lateEntry;    /* llamadas enganchadas sin cabecera */
    uint32_t lateHdr;      /* cabeceras recuperadas por slow data */
    uint32_t frames;       /* tramas de voz */
    uint32_t fecFail;      /* tramas con FEC irrecuperable */
    uint32_t errBits;      /* bits corregidos por Golay (suma) */
    uint32_t errMax;       /* peor trama */
    uint32_t gaps;         /* huecos de muestras durante llamada (cortan la sync) */
    uint32_t ends;         /* finales de llamada (patrón de fin, sync perdida o gap) */
    uint32_t voiceGapMax;  /* mayor separación entre tramas de voz, ms */
    uint32_t syncMaxMs;    /* mayor espera en la salida de audio, ms */
    uint32_t audioFail;    /* tramas sin salida de audio disponible */
    uint32_t afDrops0;     /* contador de bloques AF perdidos al último reset */
    long long lastVoice;
};
static DstarBench dsb;
static volatile uint16_t dstarBenchToneHz = 0;   /* != 0: TX con tono, sin micrófono */
static uint32_t dstarBenchPhase = 0;

extern "C" void dstar_bench_setTone(uint16_t hz)
{
    dstarBenchToneHz = hz;
    dstarBenchPhase = 0;
}

extern "C" int dstar_bench_report(char *out, size_t n)
{
    uint32_t drops = 0;
#ifdef PLATFORM_DM32UV
    drops = hrc7000_dm32_afrx_drops();
#endif
    uint32_t avgX100 = dsb.frames ? (dsb.errBits * 100u) / dsb.frames : 0u;
    int len = snprintf(out, n,
        "llamadas=%lu sinCab=%lu cabTarde=%lu tramas=%lu fecMal=%lu errProm=%lu.%02lu errMax=%lu "
        "huecos=%lu finales=%lu vozHuecoMax=%lums audioEsperaMax=%lums audioFalla=%lu afPerdidos=%lu",
        (unsigned long)dsb.calls, (unsigned long)dsb.lateEntry, (unsigned long)dsb.lateHdr,
        (unsigned long)dsb.frames, (unsigned long)dsb.fecFail,
        (unsigned long)(avgX100 / 100u), (unsigned long)(avgX100 % 100u),
        (unsigned long)dsb.errMax, (unsigned long)dsb.gaps, (unsigned long)dsb.ends,
        (unsigned long)dsb.voiceGapMax, (unsigned long)dsb.syncMaxMs,
        (unsigned long)dsb.audioFail, (unsigned long)(drops - dsb.afDrops0));
    memset(&dsb, 0, sizeof(dsb));
    dsb.afDrops0 = drops;
    return len;
}

/* Seno de 64 puntos (Q15, amplitud 9000) para el tono de prueba */
static int16_t benchSine(uint32_t phase)
{
    static const int16_t q[17] = { 0, 882, 1756, 2610, 3444, 4248, 5000, 5704,
        6364, 6960, 7500, 7962, 8352, 8650, 8862, 8964, 9000 };
    uint32_t i = (phase >> 26) & 63u;          /* 64 pasos por ciclo */
    uint32_t k = i & 15u;
    int16_t v;
    switch (i >> 4) {
        case 0:  v = q[k];        break;
        case 1:  v = q[16u - k];  break;
        case 2:  v = (int16_t)-q[k];       break;
        default: v = (int16_t)-q[16u - k]; break;
    }
    return v;
}

namespace
{

constexpr size_t DSTAR_PCM_SAMPLES = 160u;
constexpr size_t DSTAR_DMA_SAMPLES = DSTAR_PCM_SAMPLES * 2u;
constexpr long long DSTAR_CALL_TIMEOUT_MS = 400;

static const uint8_t dstarSilenceFrame[DSTAR_VOICE_BYTES] = {
    0x9eu, 0x8du, 0x32u, 0x88u, 0x26u, 0x1au, 0x3fu, 0x61u, 0xe8u
};

/* Binary Gaussian 4800 sym/s RX profile (DM32-nxdn-p25 dv_engine.c) */
static const air_profile_t dstarRxProfile = {
    4800u,
    2u,
    AIR_SHAPE_GAUSS,
    45u,
    1200u,
    AIR_TIMING_CONTINUOUS,
    0u,
    0u,
    DSTAR_FRAME_BITS * DSTAR_SUPERFRAME_FRAMES,
    0u,
    DSTAR_IDLE_DIBITS,
    4u,
    {
        { 0u, 24u, 1u, AIR_SYNC_START_ONLY, 0,
          { 0xddu, 0xddu, 0xd5u, 0xd7u, 0xddu, 0xffu } },
        { 1u, 24u, 1u, AIR_SYNC_START_ONLY, 0,
          { 0x77u, 0x77u, 0x7fu, 0x7du, 0x77u, 0x55u } },
        { 2u, 24u, 1u, 0u, 0,
          { 0x77u, 0x77u, 0x75u, 0xdfu, 0xd7u, 0x7fu } },
        { 3u, 24u, 1u, 0u, 0,
          { 0xddu, 0xddu, 0xdfu, 0x75u, 0x7du, 0xd5u } },
    },
};

static void copyTrimmed(char *dst, size_t dstLen, const uint8_t *src, size_t n)
{
    size_t len = (n < (dstLen - 1u)) ? n : (dstLen - 1u);
    for (size_t i = 0; i < len; ++i) {
        uint8_t c = src[i];
        dst[i] = (c >= 0x20u && c <= 0x7Eu) ? static_cast<char>(c) : ' ';
    }
    dst[len] = '\0';
    while ((len > 0u) && (dst[len - 1u] == ' '))
        dst[--len] = '\0';
}

static void padField(uint8_t *dst, size_t n, const char *src,
                     const char *fallback)
{
    const char *s = (src != nullptr && src[0] != '\0') ? src : fallback;
    size_t slen = (s != nullptr) ? strlen(s) : 0u;
    for (size_t i = 0; i < n; ++i) {
        char c = (i < slen) ? s[i] : ' ';
        if (c >= 'a' && c <= 'z')
            c = static_cast<char>(c - 'a' + 'A');
        dst[i] = static_cast<uint8_t>(c);
    }
}

/* Format a D-Star 8-char RPT1/RPT2 callsign with the module letter strictly in
 * column 8 (index 7), as required by ircDDBGateway / MMDVMHost / Pi-Star / WPSD.
 * Examples: "LU1AB B" -> "LU1AB  B", "LW1EXU B" -> "LW1EXU B", "" -> "<call> <mod>". */
static void formatDstarRepeater(uint8_t dst[8], const char *configured,
                                const char *fallbackCall, char defaultMod)
{
    memset(dst, ' ', 8u);
    const char *src = (configured != nullptr && configured[0] != '\0')
                    ? configured : fallbackCall;
    if (src == nullptr || src[0] == '\0')
        src = "N0CALL";

    char clean[9] = { 0 };
    size_t len = 0u;
    for (size_t i = 0; src[i] != '\0' && len < 8u; ++i) {
        char c = src[i];
        if (c >= 'a' && c <= 'z')
            c = static_cast<char>(c - 'a' + 'A');
        clean[len++] = c;
    }
    while (len > 0u && clean[len - 1u] == ' ')
        len--;

    char mod = defaultMod;
    if (configured != nullptr && configured[0] != '\0' && len >= 2u) {
        /* If user entered "<CALL> <MOD>" or 8-char "<CALL><MOD>", extract trailing module */
        char last = clean[len - 1u];
        if (last >= 'A' && last <= 'Z' && (len == 8u || clean[len - 2u] == ' ')) {
            mod = last;
            len--;
            while (len > 0u && clean[len - 1u] == ' ')
                len--;
        }
    }

    size_t callLen = (len > 7u) ? 7u : len;
    for (size_t i = 0; i < callLen; ++i)
        dst[i] = static_cast<uint8_t>(clean[i]);
    dst[7] = static_cast<uint8_t>(mod);
}

static bool isDstarGatewayCommand(const char *ur)
{
    if (ur == nullptr || strlen(ur) < 8u)
        return false;
    char c = ur[7];
    if (c >= 'a' && c <= 'z')
        c = static_cast<char>(c - 'a' + 'A');
    return (c == 'L' || c == 'U' || c == 'I' || c == 'E');
}

#ifdef PLATFORM_DM32UV
static void pushPackedBitsLsb(const uint8_t *bytes, size_t nbits)
{
    uint8_t unpacked[128];
    size_t i = 0;
    while (i < nbits) {
        size_t chunk = nbits - i;
        if (chunk > sizeof(unpacked))
            chunk = sizeof(unpacked);
        for (size_t k = 0; k < chunk; ++k) {
            size_t b = i + k;
            unpacked[k] = static_cast<uint8_t>((bytes[b >> 3] >> (b & 7u)) & 1u);
        }
        hrc7000_dm32_gmsk_push_bits(unpacked, chunk);
        i += chunk;
    }
}
#endif

} // namespace

struct OpMode_DSTAR::Impl {
    air_softmodem_t softmodem;
    dstar_stream_t rxStreamParser;
    dstar_ambe_t codec;
    uint32_t sampleTimeUs;
    long long lastVoiceMs;
    rtxStatus_t *curStatus;
    OpMode_DSTAR *owner;

    /* Audio DMA buffers */
    stream_sample_t rxBuf[DSTAR_DMA_SAMPLES];
    stream_sample_t txBuf[DSTAR_DMA_SAMPLES];

    /* TX framing state */
    uint8_t txSlowHeader[DSTAR_HEADER_WITH_FCS];
    dstar_tx_data_t txData;
    uint8_t txSeq;
    uint8_t txCycle;

    /* MBE TX voice conditioner state (236 Hz HPF + fixed-point Q8 soft-knee AGC) */
    int32_t hpfPrevX;
    int32_t hpfPrevY;
    uint16_t agcGainQ8;
    /* MBE RX post-filter continuity sample */
    int16_t rxPrevSample;

    static inline int16_t softLimit16(int32_t s)
    {
        constexpr int32_t KNEE = 24000;
        if (s > KNEE) {
            s = KNEE + ((s - KNEE) >> 2);
            if (s > 31500) s = 31500;
        } else if (s < -KNEE) {
            s = -KNEE + ((s + KNEE) >> 2);
            if (s < -31500) s = -31500;
        }
        return static_cast<int16_t>(s);
    }

    static void applyHeader(Impl *im, const dstar_header_t *hdr)
    {
        if (im->curStatus == nullptr || hdr == nullptr)
            return;
        copyTrimmed(im->curStatus->DSTAR_my1, sizeof(im->curStatus->DSTAR_my1),
                    hdr->my, 8u);
        copyTrimmed(im->curStatus->DSTAR_my2, sizeof(im->curStatus->DSTAR_my2),
                    hdr->suffix, 4u);
        copyTrimmed(im->curStatus->DSTAR_ur, sizeof(im->curStatus->DSTAR_ur),
                    hdr->ur, 8u);
        copyTrimmed(im->curStatus->DSTAR_rpt1, sizeof(im->curStatus->DSTAR_rpt1),
                    hdr->rpt1, 8u);
        copyTrimmed(im->curStatus->DSTAR_rpt2, sizeof(im->curStatus->DSTAR_rpt2),
                    hdr->rpt2, 8u);
        im->curStatus->dstarOk = true;
    }

    static void onCallStart(const dstar_header_t *hdr, void *ctx)
    {
        auto *im = static_cast<Impl *>(ctx);
        dstar_ambe_reset(&im->codec);
        im->rxPrevSample = 0;
        im->lastVoiceMs = getTick();
        im->owner->callActive = true;
        if (hdr != nullptr) dsb.calls++; else dsb.lateEntry++;
        dsb.lastVoice = 0;
        if (im->curStatus != nullptr) {
            im->curStatus->DSTAR_msg[0] = '\0';
            if (hdr != nullptr) {
                applyHeader(im, hdr);
            } else {
                im->curStatus->dstarOk = true;
            }
        }
    }

    static void onLateHeader(const dstar_header_t *hdr, void *ctx)
    {
        auto *im = static_cast<Impl *>(ctx);
        applyHeader(im, hdr);
        dsb.lateHdr++;
    }

    static void onMessage(const char text[DSTAR_MESSAGE_CHARS + 1], void *ctx)
    {
        auto *im = static_cast<Impl *>(ctx);
        if (im->curStatus != nullptr && text != nullptr) {
            strncpy(im->curStatus->DSTAR_msg, text,
                    sizeof(im->curStatus->DSTAR_msg) - 1u);
            im->curStatus->DSTAR_msg[sizeof(im->curStatus->DSTAR_msg) - 1u] = '\0';
        }
    }

    static void onVoice(const uint8_t frame[DSTAR_VOICE_BYTES], void *ctx)
    {
        auto *im = static_cast<Impl *>(ctx);
        OpMode_DSTAR *self = im->owner;
        im->lastVoiceMs = getTick();
        self->callActive = true;

        uint8_t ambeBits[DSTAR_AMBE_BITS];
        int errs = 0;
        bool ok = dstar_ambe_wire_decode_errs(frame, ambeBits, &errs);
        {
            long long t = getTick();
            if (dsb.lastVoice != 0) {
                uint32_t gap = (uint32_t)(t - dsb.lastVoice);
                if (gap > dsb.voiceGapMax) dsb.voiceGapMax = gap;
            }
            dsb.lastVoice = t;
            dsb.frames++;
            if (!ok) {
                dsb.fecFail++;
            } else {
                dsb.errBits += (uint32_t)errs;
                if ((uint32_t)errs > dsb.errMax) dsb.errMax = (uint32_t)errs;
            }
        }

        uint8_t pthSts = audioPath_getStatus(self->rxAudioPath);
        if (pthSts == PATH_CLOSED) {
            self->rxAudioPath = audioPath_request(SOURCE_MCU, SINK_SPK, PRIO_RX);
            pthSts = audioPath_getStatus(self->rxAudioPath);
        }
        if (pthSts != PATH_OPEN) {
            dsb.audioFail++;
            return;
        }

        if (self->rxStream < 0) {
            memset(im->rxBuf, 0, sizeof(im->rxBuf));
            self->rxStream = audioStream_start(
                self->rxAudioPath, im->rxBuf, DSTAR_DMA_SAMPLES, 8000u,
                static_cast<uint8_t>(STREAM_OUTPUT) | static_cast<uint8_t>(BUF_CIRC_DOUBLE));
            if (self->rxStream < 0)
                return;
            outputStream_sync(self->rxStream, false);
        }

        stream_sample_t *dst = outputStream_getIdleBuffer(self->rxStream);
        if (dst == nullptr) {
            dsb.audioFail++;
            return;
        }

        bool optOn = (im->curStatus == nullptr) || im->curStatus->dstarAgc;
        if (optOn) {
            /* Use MBE's native Packet Loss Concealment (bits == NULL on FEC failure)
             * instead of hard silence clicks, then apply a gentle zero-phase 3-tap
             * [1, 6, 1]/8 post-filter + +2 dB soft-limited makeup gain. */
            dstar_ambe_decode(&im->codec, ok ? ambeBits : nullptr, dst);
            int16_t prev = im->rxPrevSample;
            for (size_t i = 0; i < DSTAR_PCM_SAMPLES; ++i) {
                int16_t cur = dst[i];
                int16_t nxt = ((i + 1u) < DSTAR_PCM_SAMPLES) ? dst[i + 1u] : cur;
                int32_t flt = ((int32_t)prev + (int32_t)cur * 6 + (int32_t)nxt + 4) >> 3;
                prev = cur;
                dst[i] = softLimit16((flt * 5) >> 2);
            }
            im->rxPrevSample = prev;
        } else {
            if (ok)
                dstar_ambe_decode(&im->codec, ambeBits, dst);
            else
                memset(dst, 0, DSTAR_PCM_SAMPLES * sizeof(int16_t));
        }

        long long ts = getTick();
        outputStream_sync(self->rxStream, true);
        uint32_t waited = (uint32_t)(getTick() - ts);
        if (waited > dsb.syncMaxMs) dsb.syncMaxMs = waited;
    }

    static void onCallEnd(void *ctx)
    {
        auto *im = static_cast<Impl *>(ctx);
        dsb.ends++;
        im->owner->callActive = false;
        im->owner->stopRxAudio();
        if (im->curStatus != nullptr)
            im->curStatus->dstarOk = false;
    }

    static void onSoftmodemChunk(const air_chunk_t *chunk, void *ctx)
    {
        auto *im = static_cast<Impl *>(ctx);
        if (chunk == nullptr)
            return;
        if ((chunk->flags & AIR_CHUNK_GAP) && im->owner->callActive)
            dsb.gaps++;
        if (chunk->flags & (AIR_CHUNK_GAP | AIR_CHUNK_NO_SIGNAL)) {
            dstar_stream_reset(&im->rxStreamParser);
            if (chunk->flags & AIR_CHUNK_NO_SIGNAL)
                return;
        }
        for (uint16_t i = 0; i < chunk->nsyms; ++i) {
            unsigned sym = (chunk->hard[i >> 2] >> (6u - 2u * (i & 3u))) & 3u;
            dstar_stream_bit(&im->rxStreamParser, (sym & 2u) ? 0u : 1u);
        }
    }
};

OpMode_DSTAR::OpMode_DSTAR()
    : impl(nullptr), startRx(false), startTx(false), callActive(false),
      rxAudioPath(0), txAudioPath(0), rxStream(-1), txStream(-1)
{
    memset(&micDcBlock, 0, sizeof(micDcBlock));
}

OpMode_DSTAR::~OpMode_DSTAR()
{
    disable();
}

void OpMode_DSTAR::stopRxAudio()
{
    if (rxStream >= 0) {
        audioStream_terminate(rxStream);
        rxStream = -1;
    }
    audioPath_release(rxAudioPath);
    rxAudioPath = 0;
}

void OpMode_DSTAR::stopTxAudio()
{
    if (txStream >= 0) {
        audioStream_terminate(txStream);
        txStream = -1;
    }
    audioPath_release(txAudioPath);
    txAudioPath = 0;
}

void OpMode_DSTAR::enable()
{
    if (impl == nullptr) {
        impl = static_cast<Impl *>(calloc(1, sizeof(Impl)));
    }
    if (impl != nullptr) {
        impl->owner = this;
        dstar_stream_ops_t ops = {
            Impl::onCallStart,
            Impl::onVoice,
            Impl::onCallEnd,
            Impl::onMessage,
            nullptr,
            Impl::onLateHeader,
        };
        dstar_stream_init(&impl->rxStreamParser, &ops, impl);
        air_softmodem_rx_open(&impl->softmodem, &dstarRxProfile, 8000u, 0u,
                              Impl::onSoftmodemChunk, impl);
        dstar_ambe_reset(&impl->codec);
        impl->sampleTimeUs = 0;
        impl->lastVoiceMs = 0;
    }

    dsp_resetState(micDcBlock);
    callActive = false;
    startRx = true;
    startTx = false;
}

void OpMode_DSTAR::disable()
{
    startRx = false;
    startTx = false;
    callActive = false;
    platform_ledOff(GREEN);
    platform_ledOff(RED);

#ifdef PLATFORM_DM32UV
    hrc7000_dm32_afrx_stop();
    hrc7000_dm32_gmsk_stop();
#endif

    stopRxAudio();
    stopTxAudio();
    radio_disableRtx();

    if (impl != nullptr) {
        free(impl);
        impl = nullptr;
    }
}

void OpMode_DSTAR::update(rtxStatus_t *const status, const bool newCfg)
{
    (void)newCfg;
    if (impl != nullptr)
        impl->curStatus = status;

    switch (status->opStatus) {
        case OFF:
            offState(status);
            break;
        case RX:
            rxState(status);
            break;
        case TX:
            txState(status);
            break;
        default:
            break;
    }

    switch (status->opStatus) {
        case RX:
            platform_ledOff(RED);
            if (callActive)
                platform_ledOn(GREEN);
            else
                platform_ledOff(GREEN);
            break;
        case TX:
            platform_ledOff(GREEN);
            platform_ledOn(RED);
            break;
        default:
            platform_ledOff(GREEN);
            platform_ledOff(RED);
            break;
    }
}

void OpMode_DSTAR::offState(rtxStatus_t *const status)
{
    stopTxAudio();
    radio_disableRtx();

    if (startRx) {
        status->opStatus = RX;
        return;
    }

    if (platform_getPttStatus() && (status->txDisable == 0)) {
        startTx = true;
        status->opStatus = TX;
        return;
    }

    sleepFor(0, 30);
}

void OpMode_DSTAR::rxState(rtxStatus_t *const status)
{
    if (startRx) {
        startRx = false;
        callActive = false;
        status->dstarOk = false;
        if (impl != nullptr) {
            dstar_stream_reset(&impl->rxStreamParser);
            air_softmodem_rx_reset(&impl->softmodem);
        }
        radio_enableRx();
#ifdef PLATFORM_DM32UV
        hrc7000_dm32_afrx_start();
#endif
    }

#ifdef PLATFORM_DM32UV
    if (impl != nullptr) {
        if (!hrc7000_dm32_afrx_running()) {
            sleepFor(0, 20);
        } else {
            /* Vaciar todo lo acumulado en cada vuelta (hasta 8 x 32 ms): con
             * una sola lectura por vuelta la entrada se atrasaba y perdía
             * bloques, que cortaban la sincronía de la llamada. */
            int16_t buf[256];
            uint32_t tmo = 35u;
            for (int pass = 0; pass < 8; ++pass) {
                size_t n = hrc7000_dm32_afrx_read(buf, 256u, tmo);
                if (n == 0u)
                    break;
                tmo = 0u;
                air_softmodem_rx(&impl->softmodem, buf, static_cast<uint16_t>(n),
                                 impl->sampleTimeUs);
                impl->sampleTimeUs += static_cast<uint32_t>(n) * 125u;
                if (n < 256u)
                    break;
            }
        }
    } else {
        sleepFor(0, 20);
    }
#else
    sleepFor(0, 30);
#endif

    if (callActive && (impl != nullptr)
        && ((getTick() - impl->lastVoiceMs) > DSTAR_CALL_TIMEOUT_MS)) {
        callActive = false;
        status->dstarOk = false;
        stopRxAudio();
    }

    if (platform_getPttStatus() && (status->txDisable == 0)) {
#ifdef PLATFORM_DM32UV
        hrc7000_dm32_afrx_stop();
#endif
        callActive = false;
        status->dstarOk = false;
        stopRxAudio();
        status->opStatus = OFF;
    }
}

void OpMode_DSTAR::txState(rtxStatus_t *const status)
{
    if (impl == nullptr) {
        status->opStatus = OFF;
        startRx = true;
        return;
    }

    if (startTx) {
        startTx = false;
        dstar_ambe_reset(&impl->codec);
        dsp_resetState(micDcBlock);
        impl->hpfPrevX = 0;
        impl->hpfPrevY = 0;
        impl->agcGainQ8 = 512u; /* start at 2.0x nominal gain */

        /* Build D-Star radio header from OpenRTX settings.
         * Reflector/gateway commands (REF/XRF/DCS/XLX...L, U, I, E) require
         * DSTAR_FLAG_REPEATER (0x40) and column-8 aligned RPT1/RPT2 (<CALL> B/C
         * and <CALL> G) so MMDVMHost / ircDDBGateway / WPSD process them. */
        dstar_header_t hdr;
        memset(&hdr, 0, sizeof(hdr));
        bool userRouted = (state.settings.dstar_rpt1[0] != '\0')
                       || (state.settings.dstar_rpt2[0] != '\0');
        bool gwCmd = isDstarGatewayCommand(state.settings.dstar_urcall);
        bool routed = userRouted || gwCmd;
        hdr.flags[0] = routed ? DSTAR_FLAG_REPEATER : 0x00u;
        if (routed) {
            char bandMod = (status->txFrequency >= 280000000u) ? 'B' : 'C';
            formatDstarRepeater(hdr.rpt1, state.settings.dstar_rpt1,
                                state.settings.callsign, bandMod);
            formatDstarRepeater(hdr.rpt2, state.settings.dstar_rpt2,
                                state.settings.callsign, 'G');
        } else {
            padField(hdr.rpt2, 8u, "", "DIRECT  ");
            padField(hdr.rpt1, 8u, "", "DIRECT  ");
        }
        padField(hdr.ur, 8u, state.settings.dstar_urcall, "CQCQCQ  ");
        padField(hdr.my, 8u, state.settings.callsign, "N0CALL  ");
        padField(hdr.suffix, 4u, state.settings.dstar_suffix, "DM32");

        dstar_header_pack(&hdr, impl->txSlowHeader);
        memset(&impl->txData, 0, sizeof(impl->txData));
        size_t msgLen = strnlen(state.settings.dstar_msg, DSTAR_MESSAGE_CHARS);
        memcpy(impl->txData.message, state.settings.dstar_msg, msgLen);
        impl->txData.message[msgLen] = '\0';
        impl->txSeq = 0;
        impl->txCycle = 0;

        txAudioPath = audioPath_request(SOURCE_MIC, SINK_MCU, PRIO_TX);
        if (audioPath_getStatus(txAudioPath) == PATH_OPEN) {
            txStream = audioStream_start(
                txAudioPath, impl->txBuf, DSTAR_DMA_SAMPLES, 8000u,
                static_cast<uint8_t>(STREAM_INPUT) | static_cast<uint8_t>(BUF_CIRC_DOUBLE));
        }

        radio_enableTx();
        if (radio_getStatus() != TX) {
            /* TX refused (out-of-band / unlocked / txDisable): abort cleanly */
            stopTxAudio();
            radio_disableRtx();
            startRx = true;
            status->opStatus = OFF;
            sleepFor(0, 30);
            return;
        }

#ifdef PLATFORM_DM32UV
        /* Bit-sync settling preamble (120 ms = 576 bits of alternating 1/0)
         * helps both simplex HTs and MMDVM hotspots lock cleanly onto the header. */
        uint8_t settle[72];
        memset(settle, 0x55u, sizeof(settle));
        pushPackedBitsLsb(settle, 576u);
        uint8_t openBytes[DSTAR_OPEN_BYTES];
        dstar_open_bits(&hdr, openBytes);
        pushPackedBitsLsb(openBytes, DSTAR_OPEN_BITS);
#endif
    }

    uint8_t voiceWire[DSTAR_VOICE_BYTES];
    if (txStream >= 0) {
        dataBlock_t mic = inputStream_getData(txStream);
        if ((mic.data != nullptr) && (mic.len >= DSTAR_PCM_SAMPLES)) {
            int16_t pcm[DSTAR_PCM_SAMPLES];
            if (status->dstarAgc) {
                /* 1) DC block + 236 Hz voice HPF (strips breath/wind rumble
                 *    that confuses the MBE 512-pt FFT pitch estimator) */
                int32_t raw[DSTAR_PCM_SAMPLES];
                int32_t peak = 0;
                for (size_t i = 0; i < DSTAR_PCM_SAMPLES; ++i) {
                    int32_t x = dsp_dcBlockFilter(&micDcBlock, mic.data[i]);
                    int32_t y = ((impl->hpfPrevY + x - impl->hpfPrevX) * 27) >> 5;
                    impl->hpfPrevX = x;
                    impl->hpfPrevY = y;
                    raw[i] = y;
                    int32_t a = (y < 0) ? -y : y;
                    if (a > peak) peak = a;
                }
                /* 2) Fixed-point Q8 AGC (1.0x .. 3.5x): target scaled peak ~18000,
                 *    fast attack on loud voice, gentle release on speech, hold on silence */
                int32_t outPeak = (peak * (int32_t)impl->agcGainQ8) >> 8;
                if (outPeak > 22000) {
                    uint16_t target = (peak > 0)
                        ? static_cast<uint16_t>((18000u * 256u) / (uint32_t)peak)
                        : 256u;
                    if (target < 256u) target = 256u;
                    impl->agcGainQ8 = static_cast<uint16_t>((impl->agcGainQ8 + target) >> 1);
                } else if ((peak > 450) && (outPeak < 14000)) {
                    uint16_t next = static_cast<uint16_t>(impl->agcGainQ8 + 20u);
                    if (next > 896u) next = 896u; /* max 3.5x */
                    impl->agcGainQ8 = next;
                }
                /* 3) Apply gain + soft-knee limiter (no hard clipping harmonics) */
                for (size_t i = 0; i < DSTAR_PCM_SAMPLES; ++i) {
                    int32_t s = (raw[i] * (int32_t)impl->agcGainQ8) >> 8;
                    pcm[i] = Impl::softLimit16(s);
                }
            } else {
                for (size_t i = 0; i < DSTAR_PCM_SAMPLES; ++i) {
                    int32_t s = dsp_dcBlockFilter(&micDcBlock, mic.data[i]) * 2;
                    if (s > 32767) s = 32767;
                    else if (s < -32768) s = -32768;
                    pcm[i] = static_cast<int16_t>(s);
                }
            }
            if (dstarBenchToneHz != 0u) {
                /* Banco: tono de prueba en lugar del micrófono */
                uint32_t step = (uint32_t)(((uint64_t)dstarBenchToneHz << 32) / 8000u);
                for (size_t i = 0; i < DSTAR_PCM_SAMPLES; ++i) {
                    pcm[i] = benchSine(dstarBenchPhase);
                    dstarBenchPhase += step;
                }
            }
            uint8_t ambeBits[DSTAR_AMBE_BITS];
            dstar_ambe_encode(&impl->codec, pcm, ambeBits);
            dstar_ambe_wire_encode(ambeBits, voiceWire);
        } else {
            memcpy(voiceWire, dstarSilenceFrame, sizeof(voiceWire));
            sleepFor(0, 20);
        }
    } else {
        memcpy(voiceWire, dstarSilenceFrame, sizeof(voiceWire));
        sleepFor(0, 20);
    }

    uint8_t slow[DSTAR_SLOW_DATA_BYTES];
    uint8_t dvFrame[DSTAR_FRAME_BYTES];
    dstar_slow_tx(impl->txSlowHeader, &impl->txData, impl->txSeq, impl->txCycle,
                  slow);
    dstar_frame_encode(dvFrame, voiceWire, slow, impl->txSeq);
    if (++impl->txSeq >= DSTAR_SUPERFRAME_FRAMES) {
        impl->txSeq = 0;
        impl->txCycle++;
    }

#ifdef PLATFORM_DM32UV
    pushPackedBitsLsb(dvFrame, DSTAR_FRAME_BITS);
#endif

    if ((platform_getPttStatus() == false) || (status->txDisable != 0)
        || (state.devStatus != RUNNING)) {
#ifdef PLATFORM_DM32UV
        pushPackedBitsLsb(dstar_end, DSTAR_END_BITS);
        hrc7000_dm32_gmsk_stop();
#endif
        dstarBenchToneHz = 0u;   /* el próximo PTT real vuelve al micrófono */
        stopTxAudio();
        radio_disableRtx();
        startRx = true;
        status->opStatus = OFF;
    }
}
