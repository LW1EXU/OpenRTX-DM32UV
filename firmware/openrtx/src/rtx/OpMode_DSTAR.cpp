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
#include "core/threads.h"
#include <cstdlib>
#include <cstring>
#include <pthread.h>
#include <time.h>

#ifdef PLATFORM_DM32UV
#include "drivers/baseband/hrc7000_dm32.h"
#include "drivers/baseband/afcap_diag.h"
#endif

extern "C" {
#include "air/air_softmodem.h"
#include "dstar/ambe2400.h"
#include "dstar/ambe_wire.h"
#include "dstar/dv_frame.h"
#include "dstar/dv_stream.h"
}

namespace
{

constexpr size_t DSTAR_PCM_SAMPLES = 160u;
constexpr size_t DSTAR_DMA_SAMPLES = DSTAR_PCM_SAMPLES * 2u;
constexpr long long DSTAR_CALL_TIMEOUT_MS = 400;

/* RX playout (jitter buffer). AF samples arrive in 32 ms blocks, so voice
 * frames reach onVoice() in bursts of 1-2 while the speaker drains one every
 * 20 ms. The old code decoded straight into the speaker's 2 x 20 ms ring and
 * blocked the RX thread on it: a late frame made the ring replay 20 ms of stale
 * audio (choppy/robotic RX) and the blocked thread lost AF samples. Now the RX
 * thread only queues frames; a player thread starts after RX_PREBUF frames
 * (60 ms) and conceals a missing frame with MBE repetition instead. */
constexpr unsigned RX_Q_SIZE = 16u;        /* power of two */
constexpr unsigned RX_PREBUF = 3u;         /* frames before playback starts */
constexpr unsigned RX_Q_MAX_LAG = 8u;      /* above this, drop the oldest */
constexpr unsigned RX_MAX_CONCEAL = 4u;    /* 80 ms of concealment, then close */
constexpr size_t PLAYER_STACK = 4096u;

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

    /* RX playout queue: 49 AMBE bits packed LSB-first + FEC flag */
    struct RxFrame {
        uint64_t bits;
        bool ok;
    };
    RxFrame rxQ[RX_Q_SIZE];
    unsigned rxQHead;              /* write index (monotonic) */
    unsigned rxQTail;              /* read index (monotonic) */
    volatile bool rxCallOpen;      /* between onCallStart and onCallEnd */
    volatile bool rxCodecReset;    /* player resets the decoder before use */
    volatile bool playerStop;
    bool playerJoinable;
    pthread_t player;
    pthread_mutex_t qMtx;
    pthread_cond_t qCond;
    /* statistics (diagnostics) */
    volatile uint32_t statFrames;
    volatile uint32_t statConceal;
    volatile uint32_t statDropped;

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
#ifdef PLATFORM_DM32UV
        afcap_arm('D', 1500u);
#endif
        pthread_mutex_lock(&im->qMtx);
        im->rxQTail = im->rxQHead;
        im->rxCodecReset = true;
        im->rxCallOpen = true;
        pthread_mutex_unlock(&im->qMtx);
        im->lastVoiceMs = getTick();
        im->owner->callActive = true;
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
        RxFrame f;
        f.ok = dstar_ambe_wire_decode(frame, ambeBits);
        f.bits = 0u;
        for (unsigned i = 0; i < DSTAR_AMBE_BITS; ++i)
            f.bits |= static_cast<uint64_t>(ambeBits[i] & 1u) << i;

        pthread_mutex_lock(&im->qMtx);
        if (!im->rxCallOpen) {          /* voice without a header (late entry) */
            im->rxCallOpen = true;
            im->rxCodecReset = true;
        }
        if ((im->rxQHead - im->rxQTail) >= RX_Q_MAX_LAG) {
            im->rxQTail++;              /* latency bound: drop the oldest */
            im->statDropped = im->statDropped + 1u;
        }
        im->rxQ[im->rxQHead & (RX_Q_SIZE - 1u)] = f;
        im->rxQHead++;
        pthread_cond_signal(&im->qCond);
        pthread_mutex_unlock(&im->qMtx);

        startPlayer(im);
    }

    /* Post-filter for decoded MBE audio: zero-phase 3-tap presence filter
     * [-1, 10, -1]/8 (0 dB at DC, +1.9 dB @ 2 kHz, +3.1 dB @ 3 kHz) + +6 dB
     * soft-limited makeup gain (the decoder runs with 9 dB of headroom,
     * ambe2400.c RX_HEADROOM, so voice peaks are soft-limited here instead of
     * hard-clipped at 32767 inside the synthesis: 0.1-0.6 % of the samples of
     * real captures clipped before). (The previous [1, 6, 1]/8 low-pass, -4.8 dB
     * @ 3 kHz, made RX sound muffled.) */
    static void postFilter(Impl *im, int16_t *dst)
    {
        int16_t prev = im->rxPrevSample;
        for (size_t i = 0; i < DSTAR_PCM_SAMPLES; ++i) {
            int16_t cur = dst[i];
            int16_t nxt = ((i + 1u) < DSTAR_PCM_SAMPLES) ? dst[i + 1u] : cur;
            int32_t flt = ((int32_t)cur * 10 - (int32_t)prev - (int32_t)nxt + 4) >> 3;
            prev = cur;
            dst[i] = softLimit16(flt * 2);
        }
        im->rxPrevSample = prev;
    }

    /* Wait for playable data: RX_PREBUF frames, or any frame once the call
     * ended (short tail). Returns false when asked to stop. */
    static bool waitForData(Impl *im)
    {
        pthread_mutex_lock(&im->qMtx);
        for (;;) {
            unsigned n = im->rxQHead - im->rxQTail;
            if (im->playerStop) {
                pthread_mutex_unlock(&im->qMtx);
                return false;
            }
            if ((n >= RX_PREBUF) || ((n > 0u) && !im->rxCallOpen))
                break;
            struct timespec ts;
#if defined(_MIOSIX)
            clock_gettime(CLOCK_MONOTONIC, &ts);  /* Miosix condvars: monotonic */
#else
            clock_gettime(CLOCK_REALTIME, &ts);   /* POSIX default clock */
#endif
            ts.tv_nsec += 100000000L;   /* 100 ms: bounded wait */
            if (ts.tv_nsec >= 1000000000L) {
                ts.tv_sec += 1;
                ts.tv_nsec -= 1000000000L;
            }
            pthread_cond_timedwait(&im->qCond, &im->qMtx, &ts);
        }
        pthread_mutex_unlock(&im->qMtx);
        return true;
    }

    static void *playerMain(void *arg)
    {
        auto *im = static_cast<Impl *>(arg);
        OpMode_DSTAR *self = im->owner;

        while (waitForData(im)) {
            pathId path = audioPath_request(SOURCE_MCU, SINK_SPK, PRIO_RX);
            if (audioPath_getStatus(path) != PATH_OPEN) {
                /* Speaker busy with something of higher priority: discard */
                audioPath_release(path);
                pthread_mutex_lock(&im->qMtx);
                im->rxQTail = im->rxQHead;
                pthread_mutex_unlock(&im->qMtx);
                continue;
            }
            memset(im->rxBuf, 0, sizeof(im->rxBuf));
            streamId sid = audioStream_start(path, im->rxBuf, DSTAR_DMA_SAMPLES, 8000u,
                static_cast<uint8_t>(STREAM_OUTPUT) | static_cast<uint8_t>(BUF_CIRC_DOUBLE));
            if (sid < 0) {
                audioPath_release(path);
                continue;
            }
            outputStream_sync(sid, false);

            unsigned conceal = 0u;
            while (!im->playerStop) {
                if (audioPath_getStatus(path) != PATH_OPEN)
                    break;
                RxFrame f;
                bool have = false;
                bool reset = false;
                bool open;
                pthread_mutex_lock(&im->qMtx);
                if (im->rxQHead != im->rxQTail) {
                    f = im->rxQ[im->rxQTail & (RX_Q_SIZE - 1u)];
                    im->rxQTail++;
                    have = true;
                }
                reset = im->rxCodecReset;
                im->rxCodecReset = false;
                open = im->rxCallOpen;
                pthread_mutex_unlock(&im->qMtx);

                if (reset) {
                    dstar_ambe_reset(&im->codec);
                    im->rxPrevSample = 0;
                }
                if (!have && (!open || (conceal >= RX_MAX_CONCEAL)))
                    break;

                stream_sample_t *dst = outputStream_getIdleBuffer(sid);
                if (dst == nullptr)
                    break;

                bool optOn = (im->curStatus == nullptr) || im->curStatus->dstarAgc;
                uint8_t bits[DSTAR_AMBE_BITS];
                if (have) {
                    for (unsigned i = 0; i < DSTAR_AMBE_BITS; ++i)
                        bits[i] = static_cast<uint8_t>((f.bits >> i) & 1u);
                    conceal = 0u;
                    im->statFrames = im->statFrames + 1u;
                } else {
                    conceal++;
                    im->statConceal = im->statConceal + 1u;
                }
                bool good = have && f.ok;
                if (optOn) {
                    /* MBE's own concealment (repeat, then mute) for FEC
                     * failures and late frames */
                    dstar_ambe_decode(&im->codec, good ? bits : nullptr, dst);
                    postFilter(im, dst);
                } else if (good) {
                    dstar_ambe_decode(&im->codec, bits, dst);
                    for (size_t i = 0; i < DSTAR_PCM_SAMPLES; ++i)
                        dst[i] = softLimit16((int32_t)dst[i] * 2);
                } else {
                    memset(dst, 0, DSTAR_PCM_SAMPLES * sizeof(int16_t));
                }
                if (!outputStream_sync(sid, true))
                    break;
            }

            /* One silent half so the ring does not loop the last frame, then a
             * graceful stop and release of the speaker. */
            stream_sample_t *dst = outputStream_getIdleBuffer(sid);
            if (dst != nullptr) {
                memset(dst, 0, DSTAR_PCM_SAMPLES * sizeof(int16_t));
                outputStream_sync(sid, true);
            }
            audioStream_stop(sid);
            audioPath_release(path);
            (void)self;
        }
        return nullptr;
    }

    static void startPlayer(Impl *im)
    {
        if (im->playerJoinable)
            return;
        im->playerStop = false;
        pthread_attr_t attr;
        pthread_attr_init(&attr);
#if defined(_MIOSIX)
        pthread_attr_setstacksize(&attr, PLAYER_STACK);
        struct sched_param param;
        param.sched_priority = THREAD_PRIO_HIGH;
        pthread_attr_setschedparam(&attr, &param);
#endif
        if (pthread_create(&im->player, &attr, playerMain, im) == 0)
            im->playerJoinable = true;
        pthread_attr_destroy(&attr);
    }

    static void stopPlayer(Impl *im)
    {
        if (!im->playerJoinable)
            return;
        pthread_mutex_lock(&im->qMtx);
        im->playerStop = true;
        im->rxCallOpen = false;
        pthread_cond_broadcast(&im->qCond);
        pthread_mutex_unlock(&im->qMtx);
        pthread_join(im->player, nullptr);
        im->playerJoinable = false;
        im->rxQTail = im->rxQHead;
    }

    static void onCallEnd(void *ctx)
    {
        auto *im = static_cast<Impl *>(ctx);
        im->owner->callActive = false;
        /* The player plays out what is queued and then releases the speaker */
        pthread_mutex_lock(&im->qMtx);
        im->rxCallOpen = false;
        pthread_cond_signal(&im->qCond);
        pthread_mutex_unlock(&im->qMtx);
        if (im->curStatus != nullptr)
            im->curStatus->dstarOk = false;
    }

    static void onSoftmodemChunk(const air_chunk_t *chunk, void *ctx)
    {
        auto *im = static_cast<Impl *>(ctx);
        if (chunk == nullptr)
            return;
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
    if (impl != nullptr)
        Impl::stopPlayer(impl);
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
        if (impl != nullptr) {
            pthread_mutex_init(&impl->qMtx, nullptr);
            pthread_cond_init(&impl->qCond, nullptr);
        }
    } else {
        Impl::stopPlayer(impl);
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
        impl->playerStop = false;
        impl->rxCallOpen = false;
        impl->rxQHead = impl->rxQTail = 0u;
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
        pthread_cond_destroy(&impl->qCond);
        pthread_mutex_destroy(&impl->qMtx);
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
            /* Vaciar todo lo acumulado (hasta 8 x 256 = 256 ms) en cada vuelta:
             * el procesamiento de voz puede bloquear este hilo en la salida de audio. */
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
                afcap_push(buf, n);
                if (n < 256u)
                    break;
            }
            afcap_service();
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
        stopTxAudio();
        radio_disableRtx();
        startRx = true;
        status->opStatus = OFF;
    }
}
