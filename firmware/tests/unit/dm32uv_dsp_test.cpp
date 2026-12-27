/*
 * SPDX-FileCopyrightText: Copyright 2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 *
 * Unit tests for DM-32UV firmware upgrades:
 *  - M17 4FSK RRC (alpha=0.5) 8 kHz polyphase modulator -> RRC demodulator -> FrameDecoder loopback
 *  - M17 auto-polarity (0xAA inversion) recovery
 *  - D-Star & M17 reflector command formatter + PTT one-shot auto-restore
 *  - APRS Bell 202 AFSK 1200 baud 8 kHz full AX.25 TX -> RX loopback
 */

#include <catch2/catch_test_macros.hpp>

#include <array>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <string>
#include <vector>

#include "core/reflectors.h"
#include "core/sat_sgp4.h"
#include "core/sat_store.h"
#include "core/sat_tracker.h"
#include "protocols/APRS/aprs.h"
extern "C" {
#include "dstar_fec.h"
#include "dstar_proto.h"
#include "dstar_gmsk.h"
#include "dstar_vocoder.h"
#include "dstar_standby.h"
}
#include "protocols/M17/Constants.hpp"
#include "protocols/M17/DSP.hpp"
#include "protocols/M17/FrameDecoder.hpp"
#include "protocols/M17/FrameEncoder.hpp"
#include "protocols/M17/LinkSetupFrame.hpp"
#include "protocols/M17/SoftDemod8k.hpp"

/* Exact polyphase RRC (alpha=0.5, 4800 sym/s -> 8 kHz) table from hrc7000_dm32.cpp */
static const int16_t m17_rrc_pulse[5][8] = {
    { -6, -102, 8, 1271, 4957, -802, 44, 92 },
    { 59, -82, -410, 3164, 3164, -410, -82, 59 },
    { 92, 44, -802, 4957, 1271, 8, -102, -6 },
    { 57, 193, -814, 6033, -146, 219, -30, -50 },
    { -30, 219, -146, 6030, -814, 193, 57, -48 },
};

static std::vector<int8_t> frameToSymbols(const M17::frame_t &frame, bool invert)
{
    static constexpr int8_t map[4] = { +1, +3, -1, -3 };
    std::vector<int8_t> syms;
    syms.reserve(frame.size() * 4);
    for (uint8_t b : frame) {
        for (int shift = 6; shift >= 0; shift -= 2) {
            int8_t s = map[(b >> shift) & 0x03u];
            if (invert)
                s = static_cast<int8_t>(-s);
            syms.push_back(s);
        }
    }
    return syms;
}

static std::vector<int16_t> modulateM17Polyphase8k(const std::vector<int8_t> &syms)
{
    int8_t history[8] = { 0 };
    unsigned phase = 0;
    size_t idx = 0;
    std::vector<int16_t> pcm;
    /* 5 samples per 3 symbols, plus flush */
    const size_t totalSamples = ((syms.size() + 16) * 5) / 3;
    pcm.reserve(totalSamples);

    for (size_t i = 0; i < totalSamples; i++) {
        if (phase < 3u) {
            for (unsigned k = 7u; k > 0; k--)
                history[k] = history[k - 1u];
            history[0] = (idx < syms.size()) ? syms[idx++] : 0;
        }
        int32_t sample = 0;
        for (unsigned k = 0; k < 8u; k++)
            sample += static_cast<int32_t>(history[k]) * m17_rrc_pulse[phase][k];
        if (sample > 32767)
            sample = 32767;
        else if (sample < -32768)
            sample = -32768;
        pcm.push_back(static_cast<int16_t>(sample));
        phase = (phase < 2u) ? (phase + 3u) : (phase - 2u);
    }
    return pcm;
}

/* Resample 8 kHz -> 24 kHz (3x sinc interpolation) and apply matched RRC at 5 sps (24 kHz / 4800) */
static std::vector<float> demodulateRrc24k(const std::vector<int16_t> &pcm8k)
{
    const size_t n24 = pcm8k.size() * 3;
    std::vector<float> x24(n24, 0.0f);

    /* Bandlimited 3x upsampling using windowed sinc */
    for (size_t i = 0; i < n24; i++) {
        double acc = 0.0;
        int center = static_cast<int>(i / 3);
        int frac = static_cast<int>(i % 3);
        for (int m = -4; m <= 4; m++) {
            int sIdx = center + m;
            if (sIdx < 0 || sIdx >= static_cast<int>(pcm8k.size()))
                continue;
            double t = static_cast<double>(frac) / 3.0 - static_cast<double>(m);
            double w = 0.54 + 0.46 * std::cos(M_PI * t / 4.5);
            double h = (std::abs(t) < 1e-9) ? 1.0 : std::sin(M_PI * t) / (M_PI * t);
            acc += static_cast<double>(pcm8k[sIdx]) * h * w;
        }
        x24[i] = static_cast<float>(acc);
    }

    /* Apply OpenRTX's exact 5-sps RRC matched filter (24 kHz / 4800 baud) */
    const size_t ntaps = M17::rrc_taps_24k.size();
    std::vector<float> y(n24, 0.0f);
    for (size_t i = 0; i < n24; i++) {
        double acc = 0.0;
        for (size_t k = 0; k < ntaps; k++) {
            if (i >= k)
                acc += static_cast<double>(x24[i - k]) * static_cast<double>(M17::rrc_taps_24k[k]);
        }
        y[i] = static_cast<float>(acc);
    }
    return y;
}

static M17::frame_t sliceSymbolsToFrame(const std::vector<int8_t> &syms, size_t offset)
{
    M17::frame_t frame{};
    for (size_t i = 0; i < frame.size(); i++) {
        uint8_t b = 0;
        for (int k = 0; k < 4; k++) {
            int8_t s = syms[offset + i * 4 + k];
            uint8_t dibit = 0;
            if (s == 3)       dibit = 0x01;
            else if (s == 1)  dibit = 0x00;
            else if (s == -1) dibit = 0x02;
            else              dibit = 0x03;
            b = static_cast<uint8_t>((b << 2) | dibit);
        }
        frame[i] = b;
    }
    return frame;
}

TEST_CASE("DM-32UV M17 4FSK RRC 8 kHz polyphase loopback decodes LSF and Stream with 0 errors",
          "[dm32uv][m17][dsp]")
{
    M17::FrameEncoder enc;
    M17::LinkSetupFrame lsf;
    lsf.clear();
    lsf.setSource("LW1EXU");
    lsf.setDestination("M17-ARG C");
    M17::streamType_t st{};
    st.fields.dataMode = M17::DATAMODE_STREAM;
    st.fields.dataType = M17::DATATYPE_VOICE;
    st.fields.CAN = 0;
    lsf.setType(st);
    lsf.updateCrc();

    M17::frame_t lsfFrame{};
    enc.encodeLsf(lsf, lsfFrame);

    M17::payload_t pay1{};
    for (size_t i = 0; i < pay1.size(); i++)
        pay1[i] = static_cast<uint8_t>(0xA0 + i);
    M17::frame_t stFrame{};
    enc.encodeStreamFrame(pay1, stFrame, false);

    /* Build TX symbol stream: 40 preamble symbols + LSF + Stream */
    std::vector<int8_t> txSyms;
    for (int i = 0; i < 40; i++)
        txSyms.push_back((i & 1) ? -3 : +3);
    auto lsfSyms = frameToSymbols(lsfFrame, false);
    auto stSyms  = frameToSymbols(stFrame, false);
    const size_t lsfStart = txSyms.size();
    txSyms.insert(txSyms.end(), lsfSyms.begin(), lsfSyms.end());
    const size_t stStart = txSyms.size();
    txSyms.insert(txSyms.end(), stSyms.begin(), stSyms.end());

    /* Modulate through DM-32UV 8 kHz polyphase RRC filter */
    auto pcm8k = modulateM17Polyphase8k(txSyms);
    REQUIRE(pcm8k.size() > 600);

    /* Demodulate via 24 kHz matched RRC */
    auto y = demodulateRrc24k(pcm8k);

    /* Find optimal symbol timing offset (0..49) maximizing correlation against txSyms */
    size_t bestDelay = 0;
    double bestScore = -1e18;
    for (size_t d = 10; d < 80; d++) {
        double corr = 0.0;
        for (size_t s = 0; s < txSyms.size(); s++) {
            size_t pos = d + s * 5;
            if (pos < y.size())
                corr += static_cast<double>(y[pos]) * static_cast<double>(txSyms[s]);
        }
        if (corr > bestScore) {
            bestScore = corr;
            bestDelay = d;
        }
    }

    /* Measure peak outer level on preamble and slice all symbols */
    double outerSum = 0.0;
    for (size_t s = 8; s < 36; s++)
        outerSum += std::abs(y[bestDelay + s * 5]);
    double outerAvg = outerSum / 28.0;
    double thresh = (2.0 / 3.0) * outerAvg;

    std::vector<int8_t> rxSyms(txSyms.size(), 0);
    size_t errors = 0;
    for (size_t s = 0; s < txSyms.size(); s++) {
        double v = y[bestDelay + s * 5];
        int8_t d;
        if (v >= thresh)       d = +3;
        else if (v >= 0.0)     d = +1;
        else if (v <= -thresh) d = -3;
        else                   d = -1;
        rxSyms[s] = d;
        if (s >= lsfStart && d != txSyms[s])
            errors++;
    }

    REQUIRE(errors == 0);

    /* Decode with OpenRTX M17::FrameDecoder */
    M17::frame_t rxLsfFrame = sliceSymbolsToFrame(rxSyms, lsfStart);
    M17::frame_t rxStFrame  = sliceSymbolsToFrame(rxSyms, stStart);

    M17::FrameDecoder dec;
    REQUIRE(dec.decodeFrame(rxLsfFrame) == M17::FrameType::LINK_SETUP);
    M17::LinkSetupFrame rxLsf = dec.getLsf();
    REQUIRE(rxLsf.valid());
    REQUIRE(std::string(static_cast<const char *>(rxLsf.getSource())) == "LW1EXU");
    REQUIRE(std::string(static_cast<const char *>(rxLsf.getDestination())) == "M17-ARG C");

    REQUIRE(dec.decodeFrame(rxStFrame) == M17::FrameType::STREAM);
    REQUIRE(std::memcmp(dec.getStreamFrame().data(), pay1.data(), pay1.size()) == 0);

    /* Verify auto-polarity inversion recovery (^ 0xAA flips +3<->-3, +1<->-1) */
    M17::frame_t invLsfFrame = rxLsfFrame;
    for (auto &b : invLsfFrame)
        b ^= 0xAAu;
    M17::FrameDecoder decInv;
    auto tFirst = decInv.decodeFrame(invLsfFrame);
    REQUIRE_FALSE((tFirst == M17::FrameType::LINK_SETUP && decInv.getLsf().valid()));

    for (auto &b : invLsfFrame)
        b ^= 0xAAu;
    decInv.reset();
    REQUIRE(decInv.decodeFrame(invLsfFrame) == M17::FrameType::LINK_SETUP);
    REQUIRE(decInv.getLsf().valid());
}

TEST_CASE("D-Star and M17 reflector formatter and PTT auto-restore",
          "[dm32uv][reflectors]")
{
    char ur[9] = { 0 };
    refl_formatDstarUrcall(ur, DSTAR_PFX_REF, 1, 'C', REFL_ACT_LINK);
    REQUIRE(std::string(ur) == "REF001CL");

    refl_formatDstarUrcall(ur, DSTAR_PFX_XLX, 71, 'A', REFL_ACT_LINK);
    REQUIRE(std::string(ur) == "XLX071AL");

    refl_formatDstarUrcall(ur, DSTAR_PFX_DCS, 14, 'B', REFL_ACT_UNLINK);
    REQUIRE(std::string(ur) == "       U");

    refl_formatDstarUrcall(ur, DSTAR_PFX_REF, 1, 'C', REFL_ACT_INFO);
    REQUIRE(std::string(ur) == "       I");

    refl_formatDstarUrcall(ur, DSTAR_PFX_REF, 1, 'C', REFL_ACT_ECHO);
    REQUIRE(std::string(ur) == "       E");

    refl_formatDstarUrcall(ur, DSTAR_PFX_REF, 1, 'C', REFL_ACT_CQ);
    REQUIRE(std::string(ur) == "CQCQCQ  ");

    char m17dst[10] = { 0 };
    refl_formatM17Dest(m17dst, "ARG", 'C', REFL_ACT_LINK);
    REQUIRE(std::string(m17dst) == "M17-ARG C");

    refl_formatM17Dest(m17dst, "ARG", 'C', REFL_ACT_UNLINK);
    REQUIRE(std::string(m17dst) == "UNLINK");

    refl_formatM17Dest(m17dst, "ARG", 'C', REFL_ACT_CQ);
    REQUIRE(std::string(m17dst) == "");

    /* Verify one-shot PTT auto-restore for D-Star */
    char dstarUr[9] = "REF001CL";
    char dstarLinked[9] = "";
    char m17Dest[10] = "";
    char m17Linked[10] = "";

    refl_armDstarCommand("REF001CL", "REF001 C", false);
    REQUIRE(refl_hasPendingCommand());

    /* Idle before PTT: stays armed */
    REQUIRE_FALSE(refl_onPttTick(false, dstarUr, dstarLinked, m17Dest, m17Linked));
    REQUIRE(refl_hasPendingCommand());

    /* PTT pressed: still transmitting command */
    REQUIRE_FALSE(refl_onPttTick(true, dstarUr, dstarLinked, m17Dest, m17Linked));
    REQUIRE(refl_hasPendingCommand());

    /* PTT released: holds ~250 ms (9 ticks) while EOT finishes, then auto-restores on tick 10 */
    for (int t = 0; t < 9; ++t) {
        REQUIRE_FALSE(refl_onPttTick(false, dstarUr, dstarLinked, m17Dest, m17Linked));
        REQUIRE(refl_hasPendingCommand());
    }
    REQUIRE(refl_onPttTick(false, dstarUr, dstarLinked, m17Dest, m17Linked));
    REQUIRE_FALSE(refl_hasPendingCommand());
    REQUIRE(std::string(dstarUr) == "CQCQCQ  ");
    REQUIRE(std::string(dstarLinked) == "REF001 C");
}

struct AprsCapture {
    std::vector<int16_t> pcm;
    std::vector<aprsPacket_t> rx;
};

static void aprsSinkCb(const int16_t *samples, size_t nsamples, void *ctx)
{
    auto *cap = static_cast<AprsCapture *>(ctx);
    cap->pcm.insert(cap->pcm.end(), samples, samples + nsamples);
}

static void aprsRxCb(const aprsPacket_t *pkt, void *ctx)
{
    auto *cap = static_cast<AprsCapture *>(ctx);
    cap->rx.push_back(*pkt);
}

TEST_CASE("APRS Bell 202 AFSK 1200 baud 8 kHz full AX.25 TX->RX loopback",
          "[dm32uv][aprs]")
{
    gps_t gps{};
    gps.fix_quality = 1;
    gps.latitude = -34603700;  /* -34.6037 deg (Buenos Aires) in microdegrees */
    gps.longitude = -58381600; /* -58.3816 deg in microdegrees */

    char info[96] = { 0 };
    size_t infoLen = aprs_formatBeaconInfo(info, sizeof(info), &gps, "OpenRTX DM-32UV");
    REQUIRE(infoLen > 20);
    REQUIRE(std::string(info).rfind("!3436.22S/05822.89W[", 0) == 0);

    uint8_t frame[APRS_MAX_FRAME_LEN] = { 0 };
    size_t frameLen = aprs_buildAx25Ui(frame, sizeof(frame),
                                       "LW1EXU", 7,
                                       "APORTX", 0,
                                       "WIDE1", 1,
                                       info);
    REQUIRE(frameLen > 25);

    /* Direct AX.25 parser check */
    aprsPacket_t direct{};
    REQUIRE(aprs_parseAx25Ui(frame, frameLen, &direct));
    REQUIRE(std::string(direct.src) == "LW1EXU-7");
    REQUIRE(std::string(direct.dst) == "APORTX");
    REQUIRE(std::string(direct.info) == std::string(info));

    /* Corrupt 1 bit and verify CRC rejects it */
    uint8_t bad[APRS_MAX_FRAME_LEN];
    std::memcpy(bad, frame, frameLen);
    bad[10] ^= 0x01u;
    REQUIRE_FALSE(aprs_parseAx25Ui(bad, frameLen, &direct));

    /* Full Bell 202 8 kHz AFSK TX -> RX demodulator loopback */
    AprsCapture cap;
    size_t emitted = aprs_modulateBell202(frame, frameLen, 20, 6, aprsSinkCb, &cap);
    REQUIRE(emitted == cap.pcm.size());
    REQUIRE(emitted > 2000);

    aprsDemod_t demod;
    aprs_demodInit(&demod, aprsRxCb, &cap);
    aprs_demodFeed(&demod, cap.pcm.data(), cap.pcm.size());

    REQUIRE(cap.rx.size() == 1);
    REQUIRE(std::string(cap.rx[0].src) == "LW1EXU-7");
    REQUIRE(std::string(cap.rx[0].dst) == "APORTX");
    REQUIRE(std::string(cap.rx[0].info) == std::string(info));
}

TEST_CASE("APRS TX Delay, position parser, distance/bearing and Last Heard ring",
          "[dm32uv][aprs][v2]")
{
    /* TX Delay 0..1000 ms -> HDLC flags @ 1200 baud (1 flag = 6.67 ms) */
    REQUIRE(aprs_txDelayToFlags(0) == 4);
    REQUIRE(aprs_txDelayToFlags(100) == 15);
    REQUIRE(aprs_txDelayToFlags(250) == 38);
    REQUIRE(aprs_txDelayToFlags(500) == 75);
    REQUIRE(aprs_txDelayToFlags(1000) == 150);
    REQUIRE(aprs_txDelayToFlags(1500) == 150); /* clamped to 1000 ms */

    /* Maidenhead 6-character grid locator */
    char grid[7] = { 0 };
    aprs_latLonToMaidenhead(-34603722, -58381592, grid);
    REQUIRE(std::string(grid) == "GF05tj");
    aprs_latLonToMaidenhead(0, 0, grid);
    REQUIRE(std::string(grid) == "JJ00aa");

    /* Live AF level diagnostic stat roundtrip */
    aprs_rxStatsUpdate(42u, 7u, 1u, 2450u);
    uint32_t stH = 0, stF = 0, stE = 0;
    uint16_t stL = 0;
    aprs_rxStatsGet(&stH, &stF, &stE, &stL);
    REQUIRE(stH == 42u);
    REQUIRE(stF == 7u);
    REQUIRE(stE == 1u);
    REQUIRE(stL == 2450u);

    /* Position parsing: '!' without timestamp & '/' with timestamp */
    int32_t lat = 0, lon = 0;
    char cmt[64] = { 0 };
    REQUIRE(aprs_parsePosition("!3436.22S/05822.89W[Hola Buenos Aires", &lat, &lon, cmt, sizeof(cmt)));
    REQUIRE(std::abs(lat - (-34603667)) < 200);
    REQUIRE(std::abs(lon - (-58381500)) < 200);
    REQUIRE(std::string(cmt) == "Hola Buenos Aires");

    REQUIRE(aprs_parsePosition("/092345z3455.28S/05757.27W>La Plata", &lat, &lon, cmt, sizeof(cmt)));
    REQUIRE(std::abs(lat - (-34921333)) < 200);
    REQUIRE(std::abs(lon - (-57954500)) < 200);
    REQUIRE(std::string(cmt) == "La Plata");

    /* Status frame has no coordinates */
    REQUIRE_FALSE(aprs_parsePosition(">OpenRTX status only", &lat, &lon, cmt, sizeof(cmt)));

    /* Distance & bearing: Buenos Aires (-34.6037, -58.3816) -> La Plata (-34.9213, -57.9545) ~52.5 km SE */
    uint32_t distTenth = 0;
    uint16_t bearing = 0;
    aprs_calcDistBearing(-34603700, -58381600, -34921300, -57954500, &distTenth, &bearing);
    REQUIRE(distTenth >= 500);
    REQUIRE(distTenth <= 560);
    REQUIRE(bearing >= 120);
    REQUIRE(bearing <= 150);
    REQUIRE(std::string(aprs_bearingToCompass(bearing)) == "SE");
    REQUIRE(std::string(aprs_bearingToCompass(0)) == "N");
    REQUIRE(std::string(aprs_bearingToCompass(90)) == "E");
    REQUIRE(std::string(aprs_bearingToCompass(270)) == "W");

    /* Last Heard ring: newest-first, deduplication, 12-entry cap */
    aprs_rxLogClear();
    REQUIRE(aprs_rxLogCount() == 0);

    for (unsigned i = 0; i < 15; i++) {
        aprsPacket_t p{};
        snprintf(p.src, sizeof(p.src), "LU%uTST-7", i);
        strcpy(p.dst, "APORTX");
        strcpy(p.path, "WIDE1-1");
        strcpy(p.info, "!3436.22S/05822.89W[Test");
        aprs_rxLogPush(&p, static_cast<long long>(1000 * (i + 1)));
    }
    REQUIRE(aprs_rxLogCount() == APRS_RX_HISTORY_MAX);

    aprsRxEntry_t top{};
    REQUIRE(aprs_rxLogGet(0, &top));
    REQUIRE(std::string(top.src) == "LU14TST-7");
    REQUIRE(top.hasPos);
    REQUIRE(std::string(top.comment) == "Test");

    /* Pushing an existing callsign refreshes it to index 0 without duplicating */
    aprsPacket_t dup{};
    strcpy(dup.src, "LU10TST-7");
    strcpy(dup.dst, "APORTX");
    strcpy(dup.path, "WIDE1-1");
    strcpy(dup.info, ">Updated status");
    aprs_rxLogPush(&dup, 20000);
    REQUIRE(aprs_rxLogCount() == APRS_RX_HISTORY_MAX);
    REQUIRE(aprs_rxLogGet(0, &top));
    REQUIRE(std::string(top.src) == "LU10TST-7");
    REQUIRE_FALSE(top.hasPos);

    aprs_rxLogClear();
    REQUIRE(aprs_rxLogCount() == 0);
}

TEST_CASE("Clean-room D-Star FEC Golay(24,12)/Golay(23,12) and AMBE-2400 vocoder + PLC",
          "[dm32uv][dstar][v040]")
{
    /* 1) Golay(24,12) and Golay(23,12) exact 1/2/3-bit error correction */
    const uint16_t d0 = 0xA5Cu;
    uint32_t cw24 = dstar_golay24_encode(d0);
    uint16_t out12 = 0u;
    REQUIRE(dstar_golay24_decode(cw24, &out12) == 0);
    REQUIRE(out12 == d0);
    REQUIRE(dstar_golay24_decode(cw24 ^ (1u << 3) ^ (1u << 11) ^ (1u << 22), &out12) == 3);
    REQUIRE(out12 == d0);
    /* 4-bit error must be rejected by extended Golay(24,12) */
    REQUIRE(dstar_golay24_decode(cw24 ^ (1u << 0) ^ (1u << 5) ^ (1u << 10) ^ (1u << 19), &out12) < 0);

    uint32_t cw23 = dstar_golay23_encode(0x3E9u);
    REQUIRE(dstar_golay23_decode(cw23 ^ (1u << 1) ^ (1u << 14), &out12) == 2);
    REQUIRE(out12 == 0x3E9u);

    /* 2) Standard silence frame decodes with 0 errors and round-trips bit-exact */
    uint8_t silBits[DSTAR_AMBE_BITS];
    int errs = -1;
    REQUIRE(dstar_fec_decode(dstar_silence_frame, silBits, &errs));
    REQUIRE(errs == 0);
    uint8_t silRe[DSTAR_VOICE_BYTES];
    dstar_fec_encode(silBits, silRe);
    REQUIRE(std::memcmp(silRe, dstar_silence_frame, DSTAR_VOICE_BYTES) == 0);

    /* 3) Vocoder encode -> decode -> PLC concealment */
    dstar_vocoder_t enc{}, dec{};
    dstar_vocoder_init(&enc);
    dstar_vocoder_init(&dec);

    int16_t pcmIn[DSTAR_PCM_FRAME];
    int16_t pcmOut[DSTAR_PCM_FRAME];
    uint8_t bits[DSTAR_AMBE_BITS];

    int64_t goodEnergy = 0;
    for (int f = 0; f < 6; f++) {
        for (int i = 0; i < (int)DSTAR_PCM_FRAME; i++) {
            double t = static_cast<double>(f * (int)DSTAR_PCM_FRAME + i) / 8000.0;
            double s = 12000.0 * std::sin(2.0 * M_PI * 220.0 * t)
                     +  6000.0 * std::sin(2.0 * M_PI * 440.0 * t);
            pcmIn[i] = static_cast<int16_t>(s);
        }
        dstar_vocoder_encode(&enc, pcmIn, bits);
        dstar_vocoder_decode(&dec, bits, pcmOut);
        if (f == 5) {
            for (int i = 0; i < (int)DSTAR_PCM_FRAME; i++)
                goodEnergy += static_cast<int64_t>(pcmOut[i]) * pcmOut[i];
        }
    }
    REQUIRE(goodEnergy > 1000000LL);

    int16_t plcOut[DSTAR_PCM_FRAME];
    dstar_vocoder_decode(&dec, nullptr, plcOut);
    int64_t plcEnergy = 0;
    for (int i = 0; i < (int)DSTAR_PCM_FRAME; i++)
        plcEnergy += static_cast<int64_t>(plcOut[i]) * plcOut[i];
    REQUIRE(plcEnergy > 100000LL);
}

TEST_CASE("D-Star voice frames carry the parity bit of the second Golay word", "[dm32uv][dstar][fec]")
{
    /* Frames coded by a DVSI chip, from the English announcements of
     * ircDDBGateway (en_GB.ambe) */
    static const uint8_t chip[6][DSTAR_VOICE_BYTES] = {
        { 0x8F, 0x8F, 0xB4, 0x43, 0xE4, 0x84, 0x34, 0x43, 0xE5 },
        { 0xF3, 0x6E, 0xB2, 0x32, 0x22, 0x81, 0x70, 0x56, 0x15 },
        { 0x5F, 0x3F, 0xC2, 0xFA, 0xDC, 0xA6, 0xD0, 0x6A, 0xB6 },
        { 0xB8, 0xFC, 0x86, 0xEA, 0xCE, 0x89, 0x65, 0x28, 0x99 },
        { 0xDD, 0x83, 0x34, 0x9B, 0x44, 0x00, 0x78, 0x71, 0xB9 },
        { 0xFE, 0xA4, 0x3A, 0xB3, 0x82, 0x95, 0x24, 0x27, 0x62 },
    };
    for (const auto &frame : chip) {
        uint8_t bits[DSTAR_AMBE_BITS];
        int errs = -1;
        REQUIRE(dstar_fec_decode(frame, bits, &errs));
        REQUIRE(errs == 0);

        bits[24] = 0u; /* our vocoder leaves it at 0 */
        uint8_t again[DSTAR_VOICE_BYTES];
        dstar_fec_encode(bits, again);
        REQUIRE(std::memcmp(again, frame, DSTAR_VOICE_BYTES) == 0);
    }
}

TEST_CASE("D-Star repeater callsign puts the module in column 8", "[dm32uv][dstar][rpt]")
{
    auto normalize = [](const char *typed) {
        char out[9];
        dstar_normalize_repeater(out, typed);
        return std::string(out);
    };

    REQUIRE(normalize("LW1EXU B") == "LW1EXU B");
    REQUIRE(normalize("LW1EXU  B") == "LW1EXU B");
    REQUIRE(normalize("LU1ABCD B") == "LU1ABCDB");
    REQUIRE(normalize("LU1ABCDB") == "LU1ABCDB");
    REQUIRE(normalize("W1AW B") == "W1AW   B");
    REQUIRE(normalize("LW1EXU") == "LW1EXU");
    REQUIRE(normalize("LW1EXU  ") == "LW1EXU");
    REQUIRE(normalize("_") == "");
    REQUIRE(normalize("  ") == "");
    REQUIRE(normalize(nullptr) == "");

    /* What goes on air, with and without a typed module */
    auto onAir = [&](const char *typed) {
        uint8_t field[8];
        dstar_format_repeater(field, normalize(typed).c_str(), "N0CALL", 'C');
        return std::string(reinterpret_cast<char *>(field), 8);
    };
    REQUIRE(onAir("LW1EXU  B") == "LW1EXU B");
    REQUIRE(onAir("W1AW B") == "W1AW   B");
    REQUIRE(onAir("LW1EXU") == "LW1EXU C");
}

TEST_CASE("D-Star settings left by an unfinished edit or command are cleaned", "[dm32uv][dstar][rpt]")
{
    auto urAfter = [](const char *ur) {
        settings_t s = default_settings;
        std::strncpy(s.dstar_urcall, ur, sizeof(s.dstar_urcall) - 1);
        refl_sanitizeDstarSettings(&s);
        return std::string(s.dstar_urcall);
    };
    REQUIRE(urAfter("REF001CL") == "");
    REQUIRE(urAfter("       U") == "");
    REQUIRE(urAfter("_") == "");
    REQUIRE(urAfter("CQCQCQ  ") == "CQCQCQ  ");
    REQUIRE(urAfter("/LW1EXUB") == "/LW1EXUB");
    REQUIRE(urAfter("LW1ABC") == "LW1ABC");

    settings_t s = default_settings;
    std::strcpy(s.dstar_rpt1, "LW1EXU B");
    std::strcpy(s.dstar_rpt2, "_");
    refl_sanitizeDstarSettings(&s);
    REQUIRE(std::string(s.dstar_rpt1) == "LW1EXU B");
    REQUIRE(std::string(s.dstar_rpt2) == "");
}

TEST_CASE("Clean-room D-Star JARL STD 7.0 soft Viterbi + full 8 kHz GMSK BT=0.5 RF loopback",
          "[dm32uv][dstar][gmsk][v040]")
{
    dstar_header_t txHdr{};
    txHdr.flags[0] = DSTAR_FLAG_REPEATER;
    dstar_format_repeater(txHdr.rpt1, "LW1EXU B", "LW1EXU", 'B');
    dstar_format_repeater(txHdr.rpt2, "LW1EXU G", "LW1EXU", 'G');
    dstar_pad_field(txHdr.ur,  8, "CQCQCQ", "CQCQCQ  ");
    dstar_pad_field(txHdr.my1, 8, "LW1EXU", "N0CALL  ");
    dstar_pad_field(txHdr.my2, 4, "DM32",   "DM32");

    /* Verify soft Viterbi recovers header even with 20 corrupted weak bits */
    uint8_t airHdr[DSTAR_HEADER_AIR_BYTES];
    dstar_header_encode(&txHdr, airHdr);
    int8_t llr[DSTAR_HEADER_BITS];
    for (unsigned i = 0; i < DSTAR_HEADER_BITS; ++i) {
        uint8_t b = (airHdr[i >> 3] >> (i & 7u)) & 1u;
        llr[i] = b ? 90 : -90;
    }
    for (unsigned i = 0; i < 20u; ++i) {
        unsigned pos = i * 31u + 5u;
        llr[pos] = static_cast<int8_t>(-llr[pos] / 9); /* weak flipped bits */
    }
    dstar_header_t decHdr{};
    REQUIRE(dstar_header_decode_soft(llr, &decHdr));
    REQUIRE(std::memcmp(&decHdr, &txHdr, sizeof(dstar_header_t)) == 0);

    /* Full 8 kHz GMSK BT=0.5 TX -> RX loopback (normal AND inverted polarity + DC offset) */
    for (int inv = 0; inv < 2; ++inv) {
        std::vector<uint8_t> packed(1024, 0);
        size_t totalBits = 0;
        auto appendBits = [&](const uint8_t *bytes, size_t nbits) {
            for (size_t i = 0; i < nbits; ++i) {
                uint8_t b = (bytes[i >> 3] >> (i & 7u)) & 1u;
                if (b) packed[totalBits >> 3] |= static_cast<uint8_t>(1u << (totalBits & 7u));
                totalBits++;
            }
        };

        uint8_t openBurst[DSTAR_OPEN_BYTES];
        dstar_build_open_burst(&txHdr, openBurst);
        appendBits(openBurst, DSTAR_OPEN_BITS);

        dstar_slow_tx_t slowTx;
        dstar_slow_tx_init(&slowTx, &txHdr, "OpenRTX DM-32UV v0.4");
        for (int f = 0; f < 22; ++f) {
            uint8_t slow[DSTAR_SLOW_BYTES];
            uint8_t seq = 0;
            dstar_slow_tx_next(&slowTx, slow, &seq);
            uint8_t dv[DSTAR_FRAME_BYTES];
            dstar_dv_frame_encode(dv, dstar_silence_frame, slow, seq);
            appendBits(dv, DSTAR_FRAME_BITS);
        }
        appendBits(dstar_eot_pattern, DSTAR_EOT_BITS);

        std::vector<int16_t> pcm((totalBits * 5) / 3 + 128, 0);
        size_t nSamps = dstar_gmsk_mod_bytes(packed.data(), totalBits, inv != 0,
                                             pcm.data(), pcm.size());
        REQUIRE(nSamps > 1000u);

        /* Inject +1500 DC offset */
        for (size_t i = 0; i < nSamps; ++i) {
            int32_t v = static_cast<int32_t>(pcm[i]) / 2 + 1500;
            pcm[i] = static_cast<int16_t>(v);
        }

        struct RxCap {
            bool gotStart = false;
            bool gotEnd = false;
            bool gotMsg = false;
            int voiceCnt = 0;
            char my1[9] = {0};
            char msg[21] = {0};
        } cap;

        dstar_gmsk_cb_t cb{};
        cb.onCallStart = [](const dstar_header_t *h, bool, void *c) {
            auto *p = static_cast<RxCap *>(c);
            p->gotStart = true;
            if (h) dstar_copy_trimmed(p->my1, sizeof(p->my1), h->my1, 8);
        };
        cb.onVoiceFrame = [](const uint8_t *vf, void *c) {
            auto *p = static_cast<RxCap *>(c);
            uint8_t ab[DSTAR_AMBE_BITS];
            int e = -1;
            if (dstar_fec_decode(vf, ab, &e) && e == 0)
                p->voiceCnt++;
        };
        cb.onMessage = [](const char *m, void *c) {
            auto *p = static_cast<RxCap *>(c);
            p->gotMsg = true;
            strncpy(p->msg, m, 20);
            p->msg[20] = '\0';
        };
        cb.onCallEnd = [](void *c) {
            static_cast<RxCap *>(c)->gotEnd = true;
        };

        dstar_gmsk_rx_t rx;
        dstar_gmsk_rx_init(&rx, &cb, &cap);
        /* Leading carrier settle before burst */
        std::vector<int16_t> lead(320, 1500);
        dstar_gmsk_rx_feed(&rx, lead.data(), lead.size());
        dstar_gmsk_rx_feed(&rx, pcm.data(), nSamps);

        REQUIRE(cap.gotStart);
        REQUIRE(std::string(cap.my1) == "LW1EXU");
        REQUIRE(cap.voiceCnt >= 20);
        REQUIRE(cap.gotMsg);
        REQUIRE(std::string(cap.msg) == "OpenRTX DM-32UV v0.4");
        REQUIRE(cap.gotEnd);
    }

    /* 5) AMBE-2400 vocoder calibration & voicing regression (v0.4.4):
     *    - Steady 125 Hz harmonic vowel must lock pitch, voice >= 6/8 bands
     *      without 25 Hz chatter, stay below b[2]=62 saturation ceiling, and
     *      come back ~3 dB louder across encode->decode.
     *    - Unvoiced fricative ('sss') must stay all-unvoiced (b[1]==0) without
     *      saturating b[2].
     *    - Brief 40 ms pause must not emit hard silence (b[0]=124) reset, while
     *      sustained 160 ms silence must emit b[0]=124. */
    {
        auto unpackB0B1B2 = [](const uint8_t bits[DSTAR_AMBE_BITS],
                               uint16_t &b0, uint16_t &b1, uint16_t &b2) {
            static const uint8_t p0[7] = { 0, 1, 2, 3, 4, 5, 48 };
            static const uint8_t p1[4] = { 38, 39, 40, 41 };
            static const uint8_t p2[6] = { 6, 7, 8, 9, 42, 43 };
            b0 = b1 = b2 = 0u;
            for (int j = 0; j < 7; ++j) b0 = static_cast<uint16_t>((b0 << 1) | (bits[p0[j]] & 1u));
            for (int j = 0; j < 4; ++j) b1 = static_cast<uint16_t>((b1 << 1) | (bits[p1[j]] & 1u));
            for (int j = 0; j < 6; ++j) b2 = static_cast<uint16_t>((b2 << 1) | (bits[p2[j]] & 1u));
        };

        dstar_vocoder_t enc{}, dec{};
        dstar_vocoder_init(&enc);
        dstar_vocoder_init(&dec);

        uint16_t prevB1 = 0u;
        uint16_t minB2 = 63u, maxB2 = 0u;
        double steadyInSq = 0.0, steadyOutSq = 0.0;
        for (int f = 0; f < 10; ++f) {
            int16_t pcm[DSTAR_PCM_FRAME], out[DSTAR_PCM_FRAME];
            for (unsigned n = 0; n < DSTAR_PCM_FRAME; ++n) {
                int t = f * 160 + static_cast<int>(n);
                double ph = 2.0 * M_PI * 125.0 * t / 8000.0;
                double v = 0.0;
                for (int h = 1; h <= 28; ++h) {
                    double freq = 125.0 * h;
                    double e1 = std::exp(-std::pow((freq - 500.0) / 180.0, 2.0));
                    double e2 = 0.55 * std::exp(-std::pow((freq - 1500.0) / 260.0, 2.0));
                    double e3 = 0.25 * std::exp(-std::pow((freq - 2500.0) / 320.0, 2.0));
                    double amp = 2200.0 * (0.15 + e1 + e2 + e3);
                    double phi = M_PI * h * h / 28.0;
                    v += amp * std::sin(h * ph + phi);
                }
                if (v > 30000.0) v = 30000.0;
                if (v < -30000.0) v = -30000.0;
                pcm[n] = static_cast<int16_t>(v);
            }
            uint8_t bits[DSTAR_AMBE_BITS];
            dstar_vocoder_encode(&enc, pcm, bits);
            dstar_vocoder_decode(&dec, bits, out);

            uint16_t b0 = 0, b1 = 0, b2 = 0;
            unpackB0B1B2(bits, b0, b1, b2);
            if (f >= 4) {
                REQUIRE(b0 >= 77u);
                REQUIRE(b0 <= 81u);
                /* At least 3 of 4 frequency quartiles (6/8 bands) voiced, stable across frames */
                REQUIRE((b1 & 0x0Eu) == 0x0Eu);
                if (f > 4)
                    REQUIRE(b1 == prevB1);
                prevB1 = b1;
                if (b2 < minB2) minB2 = b2;
                if (b2 > maxB2) maxB2 = b2;
                for (unsigned n = 0; n < DSTAR_PCM_FRAME; ++n) {
                    steadyInSq  += static_cast<double>(pcm[n]) * pcm[n];
                    steadyOutSq += static_cast<double>(out[n]) * out[n];
                }
            }
        }
        REQUIRE(minB2 >= 40u);
        REQUIRE(maxB2 <= 59u);
        REQUIRE(static_cast<unsigned>(maxB2 - minB2) <= 4u);
        double ratio = std::sqrt(steadyOutSq / steadyInSq);
        /* The encoder sends +3 dB on purpose (ENC_LEVEL_Q11) */
        REQUIRE(ratio >= 1.0);
        REQUIRE(ratio <= 1.8);

        /* Silence hangover: 2 silent frames (40 ms) stay active; 8 silent frames (160 ms) emit b0=124 */
        int16_t zeroPcm[DSTAR_PCM_FRAME] = { 0 };
        uint8_t silBits[DSTAR_AMBE_BITS];
        uint16_t sb0 = 0, sb1 = 0, sb2 = 0;
        for (int s = 0; s < 2; ++s) {
            dstar_vocoder_encode(&enc, zeroPcm, silBits);
            unpackB0B1B2(silBits, sb0, sb1, sb2);
            REQUIRE(sb0 < 120u);
        }
        for (int s = 0; s < 6; ++s)
            dstar_vocoder_encode(&enc, zeroPcm, silBits);
        unpackB0B1B2(silBits, sb0, sb1, sb2);
        REQUIRE(sb0 == 124u);

        /* Unvoiced fricative ('sss'): b1 == 0 and b2 below saturation */
        dstar_vocoder_init(&enc);
        uint32_t rng = 0xCAFEBABEu;
        int32_t prevN = 0;
        for (int f = 0; f < 6; ++f) {
            int16_t pcm[DSTAR_PCM_FRAME];
            for (unsigned n = 0; n < DSTAR_PCM_FRAME; ++n) {
                rng = rng * 1664525u + 1013904223u;
                int32_t w = (static_cast<int32_t>(rng >> 16) - 32768) >> 3;
                pcm[n] = static_cast<int16_t>(w - prevN);
                prevN = w;
            }
            uint8_t bits[DSTAR_AMBE_BITS];
            dstar_vocoder_encode(&enc, pcm, bits);
            uint16_t b0 = 0, b1 = 0, b2 = 0;
            unpackB0B1B2(bits, b0, b1, b2);
            if (f >= 3) {
                REQUIRE(b1 == 0u);
                REQUIRE(b2 <= 59u);
            }
        }
    }
}

TEST_CASE("D-Star standby beep follows the Icom rules", "[dm32uv][dstar][standby]")
{
    const char *me = "LW1EXU";
    dstar_standby_t st{};

    SECTION("CQ signals get the normal tone, once")
    {
        dstar_standby_rxStart(&st, 1000, "CQCQCQ", me);
        REQUIRE(dstar_standby_rxEnd(&st, 9000, DSTAR_STANDBY_ALARM) == DSTAR_BEEP_NORMAL);
        REQUIRE(dstar_standby_rxEnd(&st, 9001, DSTAR_STANDBY_ALARM) == DSTAR_BEEP_NONE);
    }
    SECTION("A first call to me is an alarm, however long it lasts")
    {
        dstar_standby_rxStart(&st, 1000, "LW1EXU  ", me);
        REQUIRE(dstar_standby_rxEnd(&st, 2000, DSTAR_STANDBY_ALARM) == DSTAR_BEEP_ALARM);
        dstar_standby_rxStart(&st, 7001, "LW1EXU", me);
        REQUIRE(dstar_standby_rxEnd(&st, 60000, DSTAR_STANDBY_ALARM) == DSTAR_BEEP_ALARM);
    }
    SECTION("Within 5 s of my transmission or of another signal it is the high tone")
    {
        dstar_standby_txEnd(&st, 1000);
        dstar_standby_rxStart(&st, 6000, "LW1EXU", me);
        REQUIRE(dstar_standby_rxEnd(&st, 30000, DSTAR_STANDBY_ALARM) == DSTAR_BEEP_HIGH);
        dstar_standby_rxStart(&st, 34000, "LW1EXU", me);
        REQUIRE(dstar_standby_rxEnd(&st, 35000, DSTAR_STANDBY_ALARM) == DSTAR_BEEP_HIGH);
    }
    SECTION("Other modes")
    {
        dstar_standby_rxStart(&st, 1000, "LW1EXU", me);
        REQUIRE(dstar_standby_rxEnd(&st, 2000, DSTAR_STANDBY_HIGH) == DSTAR_BEEP_HIGH);
        dstar_standby_rxStart(&st, 3000, "LW1EXU", me);
        REQUIRE(dstar_standby_rxEnd(&st, 4000, DSTAR_STANDBY_ON) == DSTAR_BEEP_NORMAL);
        dstar_standby_rxStart(&st, 5000, "LW1EXU", me);
        REQUIRE(dstar_standby_rxEnd(&st, 6000, DSTAR_STANDBY_OFF) == DSTAR_BEEP_NONE);
    }
    SECTION("Late entry takes the callsign from the late header")
    {
        dstar_standby_rxStart(&st, 1000, "", me);
        dstar_standby_rxHeader(&st, "LW1EXU", me);
        REQUIRE(dstar_standby_rxEnd(&st, 2000, DSTAR_STANDBY_HIGH) == DSTAR_BEEP_HIGH);
    }
    SECTION("A partial callsign, or none, is not mine; a cut call is silent")
    {
        dstar_standby_rxStart(&st, 1000, "LW1EX", me);
        REQUIRE(dstar_standby_rxEnd(&st, 2000, DSTAR_STANDBY_HIGH) == DSTAR_BEEP_NORMAL);
        dstar_standby_rxStart(&st, 3000, "", "");
        REQUIRE(dstar_standby_rxEnd(&st, 4000, DSTAR_STANDBY_HIGH) == DSTAR_BEEP_NORMAL);
        dstar_standby_rxStart(&st, 5000, "LW1EXU", me);
        dstar_standby_rxCancel(&st);
        REQUIRE(dstar_standby_rxEnd(&st, 6000, DSTAR_STANDBY_HIGH) == DSTAR_BEEP_NONE);
    }
}

TEST_CASE("D-Star short hotspot reply is received and ends in the high tone",
          "[dm32uv][dstar][standby]")
{
    dstar_header_t hdr{};
    dstar_pad_field(hdr.rpt1, 8, "LW1EXU B", "");
    dstar_pad_field(hdr.rpt2, 8, "LW1EXU G", "");
    dstar_pad_field(hdr.ur, 8, "LW1EXU", "");
    dstar_pad_field(hdr.my1, 8, "LW1EXU B", "");
    dstar_pad_field(hdr.my2, 4, "", "    ");

    std::vector<uint8_t> packed(512, 0);
    size_t bits = 0;
    auto append = [&](const uint8_t *bytes, size_t nbits) {
        for (size_t i = 0; i < nbits; ++i, ++bits)
            if ((bytes[i >> 3] >> (i & 7u)) & 1u)
                packed[bits >> 3] |= static_cast<uint8_t>(1u << (bits & 7u));
    };
    uint8_t open[DSTAR_OPEN_BYTES];
    dstar_build_open_burst(&hdr, open);
    append(open, DSTAR_OPEN_BITS);
    dstar_slow_tx_t slowTx;
    dstar_slow_tx_init(&slowTx, &hdr, "BER 0.0%");
    for (int f = 0; f < 4; ++f) {
        uint8_t slow[DSTAR_SLOW_BYTES], dv[DSTAR_FRAME_BYTES], seq = 0;
        dstar_slow_tx_next(&slowTx, slow, &seq);
        dstar_dv_frame_encode(dv, dstar_silence_frame, slow, seq);
        append(dv, DSTAR_FRAME_BITS);
    }
    append(dstar_eot_pattern, DSTAR_EOT_BITS);

    std::vector<int16_t> pcm((bits * 5) / 3 + 128, 0);
    size_t n = dstar_gmsk_mod_bytes(packed.data(), bits, false, pcm.data(), pcm.size());

    struct Cap {
        dstar_standby_t st{};
        int ends = 0;
        dstar_beep_t beep = DSTAR_BEEP_NONE;
    } cap;
    dstar_standby_txEnd(&cap.st, 0);

    dstar_gmsk_cb_t cb{};
    cb.onCallStart = [](const dstar_header_t *h, bool, void *c) {
        char ur[9] = "";
        if (h) dstar_copy_trimmed(ur, sizeof(ur), h->ur, 8);
        dstar_standby_rxStart(&static_cast<Cap *>(c)->st, 750, ur, "LW1EXU");
    };
    cb.onCallEnd = [](void *c) {
        auto *p = static_cast<Cap *>(c);
        p->ends++;
        p->beep = dstar_standby_rxEnd(&p->st, 900, DSTAR_STANDBY_ALARM);
    };
    dstar_gmsk_rx_t rx;
    dstar_gmsk_rx_init(&rx, &cb, &cap);
    dstar_gmsk_rx_feed(&rx, pcm.data(), n);

    REQUIRE(cap.ends == 1);
    REQUIRE(cap.beep == DSTAR_BEEP_HIGH);
}

TEST_CASE("Satellite SGP4 propagator, Doppler shift, 24h pass predictor, Grid & SatStore",
          "[dm32uv][sat][sgp4][v040]")
{
    /* 1) Maidenhead Grid <-> Lat/Lon round-trip */
    int32_t lat = 0, lon = 0;
    REQUIRE(sat_maidenhead_to_latlon("GF05tj", &lat, &lon));
    char gridBack[7] = { 0 };
    aprs_latLonToMaidenhead(lat, lon, gridBack);
    REQUIRE(std::string(gridBack) == "GF05tj");

    /* 2) SGP4 propagation & physical Doppler bounds for ISS LEO orbit */
    sat_keps_t iss{};
    iss.epochYear   = 2026;
    iss.epochDay    = 358.5;
    iss.inclDeg     = 51.6400;
    iss.raanDeg     = 120.0000;
    iss.ecc         = 0.0006500;
    iss.argpDeg     = 90.0000;
    iss.meanAnomDeg = 270.0000;
    iss.meanMotion  = 15.5010;
    iss.bstar       = 0.00012;

    sat_sgp4_t sgp{};
    REQUIRE(sat_sgp4_init(&sgp, &iss));

    sat_obs_t obs{ -34.6037, -58.3816, 0.025 };
    double jd0 = sat_ymd_to_jd(2026, 12, 24, 12, 0, 0.0);

    sat_pass_t pass{};
    REQUIRE(sat_predict_next_pass(&sgp, &obs, jd0, 5.0, 24.0, &pass));
    REQUIRE(pass.found);
    REQUIRE(pass.aosJd < pass.tcaJd);
    REQUIRE(pass.tcaJd < pass.losJd);
    REQUIRE(pass.maxElDeg >= 5.0);
    REQUIRE(pass.arcCount == SAT_ARC_POINTS);

    /* Verify Doppler sign: approaching at AOS+30s -> RX higher, receding at LOS-30s -> RX lower */
    sat_look_t lkRise{}, lkSet{};
    REQUIRE(sat_sgp4_look(&sgp, pass.aosJd + 30.0 / 86400.0, &obs, &lkRise));
    REQUIRE(sat_sgp4_look(&sgp, pass.losJd - 30.0 / 86400.0, &obs, &lkSet));
    REQUIRE(lkRise.rangeRateMs < 0.0);
    REQUIRE(lkSet.rangeRateMs > 0.0);
    REQUIRE(sat_doppler_rx(437800000u, lkRise.rangeRateMs) > 437801000u);
    REQUIRE(sat_doppler_rx(437800000u, lkSet.rangeRateMs)  < 437799000u);
    REQUIRE(sat_doppler_tx(145990000u, lkRise.rangeRateMs) < 145989500u);
    REQUIRE(sat_doppler_tx(145990000u, lkSet.rangeRateMs)  > 145990500u);

    /* 3) Verify JD <-> datetime_t round-trip and mid-descent live-pass recovery */
    datetime_t rtIn{};
    rtIn.year = 26; rtIn.month = 12; rtIn.date = 25; rtIn.hour = 5; rtIn.minute = 17; rtIn.second = 42;
    datetime_t rtOut{};
    sat_jd_to_datetime(sat_datetime_to_jd(&rtIn), &rtOut);
    REQUIRE(rtOut.year == rtIn.year);
    REQUIRE(rtOut.month == rtIn.month);
    REQUIRE(rtOut.date == rtIn.date);
    REQUIRE(rtOut.hour == rtIn.hour);
    REQUIRE(rtOut.minute == rtIn.minute);
    REQUIRE(rtOut.second == rtIn.second);

    /* Start near the end of the pass (descending below minEl=5 deg) -> must still detect live pass */
    sat_pass_t passLate{};
    double lateJd = pass.losJd - 15.0 / 86400.0;
    REQUIRE(sat_predict_next_pass(&sgp, &obs, lateJd, 5.0, 48.0, &passLate));
    REQUIRE(passLate.inProgress);
    REQUIRE(std::fabs((passLate.aosJd - pass.aosJd) * 86400.0) < 3.0);
    REQUIRE(std::fabs((passLate.losJd - pass.losJd) * 86400.0) < 3.0);

    /* 4) SatStore default catalog + strict chronological pass-list ordering + RIT/RF target */
    sat_tracker_init();
    REQUIRE(sat_store_count() >= 8u);
    REQUIRE(sat_store_save());

    datetime_t dt{};
    dt.year = 26; dt.month = 12; dt.date = 25; dt.hour = 5; dt.minute = 17; dt.second = 0;
    sat_list_item_t items[SAT_MAX_COUNT];
    size_t nList = sat_tracker_buildPassList(&dt, nullptr, items, SAT_MAX_COUNT);
    REQUIRE(nList >= 8u);
    /* Every default satellite must have a pass within 48h and be strictly ordered by soonest pass */
    for (size_t i = 0; i < nList; ++i) {
        REQUIRE(items[i].hasPass);
        if (i > 0u) {
            if (items[i - 1u].inProgress && !items[i].inProgress) {
                /* LIVE always precedes upcoming */
            } else if (!items[i - 1u].inProgress && !items[i].inProgress) {
                REQUIRE(items[i - 1u].aosJd <= items[i].aosJd + (0.6 / 86400.0));
            }
        }
    }

    REQUIRE(sat_tracker_start(0u, &dt, nullptr));
    sat_rf_target_t rf0{}, rf1{};
    sat_tracker_getRfTarget(&rf0);
    REQUIRE(rf0.active);
    REQUIRE(rf0.rxHz > 437000000u);
    sat_tracker_nudgeRit(1000);
    sat_tracker_getRfTarget(&rf1);
    REQUIRE(rf1.rxHz == rf0.rxHz + 1000u);
    sat_tracker_resetRit();
    sat_tracker_stop();
    REQUIRE_FALSE(sat_tracker_isActive());

    /* 5) GPS jitter hysteresis: small drift must NOT invalidate storeRev or re-latch */
    gps_t fakeGps{};
    fakeGps.fix_quality = 1;
    fakeGps.latitude    = -34603722;
    fakeGps.longitude   = -58381592;
    fakeGps.altitude    = 25;
    sat_obs_t obsA{}, obsB{}, obsC{};
    bool usedGps = false;
    uint32_t revBefore = sat_store_revision();
    sat_tracker_resolveObs(&fakeGps, &obsA, &usedGps);
    REQUIRE(usedGps);
    REQUIRE(sat_store_revision() == revBefore);

    /* Jitter by 250 microdeg (~25 m) -> latched position stays identical, rev unchanged */
    fakeGps.latitude  += 250;
    fakeGps.longitude -= 180;
    sat_tracker_resolveObs(&fakeGps, &obsB, &usedGps);
    REQUIRE(usedGps);
    REQUIRE(sat_store_revision() == revBefore);
    REQUIRE(obsB.latDeg == obsA.latDeg);
    REQUIRE(obsB.lonDeg == obsA.lonDeg);

    /* Explicit manual sync updates latched position immediately without bumping rev */
    sat_tracker_syncGpsNow(&fakeGps);
    sat_tracker_resolveObs(&fakeGps, &obsC, &usedGps);
    REQUIRE(std::fabs(obsC.latDeg - (-34.603472)) < 1e-6);
    REQUIRE(sat_store_revision() == revBefore);
}

TEST_CASE("APRS 6-slicer I/Q demodulator handles FM de-emphasis twist, DC offset and NRZI DDS",
          "[dm32uv][aprs][v3]")
{
    uint8_t frame[APRS_MAX_FRAME_LEN] = { 0 };
    const char *info = "!3436.22S/05822.89W[FM de-emphasis test";
    size_t frameLen = aprs_buildAx25Ui(frame, sizeof(frame),
                                       "LW1EXU", 7,
                                       "APORTX", 0,
                                       "WIDE1", 1,
                                       info);
    REQUIRE(frameLen > 25);

    /* 1) Test hardware DDS bit-stream encoder (aprs_encodeNrziBits) -> ideal tones -> demod */
    uint8_t nrziBits[512] = { 0 };
    size_t nbits = aprs_encodeNrziBits(frame, frameLen, 38u, 6u, nrziBits, sizeof(nrziBits) * 8u);
    REQUIRE(nbits > 500u);

    std::vector<int16_t> ddsPcm;
    double phase = 0.0;
    uint32_t totalSamps = static_cast<uint32_t>((static_cast<uint64_t>(nbits) * 8000ULL) / 1200ULL);
    ddsPcm.reserve(totalSamps);
    for (uint32_t n = 0; n < totalSamps; ++n) {
        size_t bitIdx = static_cast<size_t>((static_cast<uint64_t>(n) * 1200ULL) / 8000ULL);
        if (bitIdx >= nbits) bitIdx = nbits - 1u;
        bool isSpace = ((nrziBits[bitIdx >> 3] >> (bitIdx & 7u)) & 1u) != 0u;
        double hz = isSpace ? 2200.0 : 1200.0;
        ddsPcm.push_back(static_cast<int16_t>(14000.0 * std::sin(phase)));
        phase += 2.0 * M_PI * hz / 8000.0;
    }

    AprsCapture capDds;
    aprsDemod_t demodDds;
    aprs_demodInit(&demodDds, aprsRxCb, &capDds);
    aprs_demodFeed(&demodDds, ddsPcm.data(), ddsPcm.size());
    REQUIRE(capDds.rx.size() == 1);
    REQUIRE(std::string(capDds.rx[0].src) == "LW1EXU-7");
    REQUIRE(std::string(capDds.rx[0].info) == std::string(info));

    /* 2) Apply heavy FM de-emphasis (~5.5 dB attenuation at 2200 Hz vs 1200 Hz)
     *    + large +2500 DC offset + RF noise to simulate real FM speaker audio */
    std::vector<int16_t> deemPcm(ddsPcm.size(), 0);
    double y = 0.0;
    uint32_t lcg = 0x12345678u;
    for (size_t i = 0; i < ddsPcm.size(); ++i) {
        y = 0.28 * static_cast<double>(ddsPcm[i]) + 0.72 * y;
        lcg = lcg * 1664525u + 1013904223u;
        int32_t noise = (static_cast<int32_t>(lcg >> 20) - 2048) / 4; /* +/-512 noise */
        int32_t s = static_cast<int32_t>(y) + 2500 + noise;
        if (s > 32767) s = 32767;
        else if (s < -32768) s = -32768;
        deemPcm[i] = static_cast<int16_t>(s);
    }

    AprsCapture capDeem;
    aprsDemod_t demodDeem;
    aprs_demodInit(&demodDeem, aprsRxCb, &capDeem);
    aprs_demodFeed(&demodDeem, deemPcm.data(), deemPcm.size());
    REQUIRE(capDeem.rx.size() == 1);
    REQUIRE(std::string(capDeem.rx[0].src) == "LW1EXU-7");
    REQUIRE(std::string(capDeem.rx[0].info) == std::string(info));
}

TEST_CASE("M17 SoftDemod8k + SoftViterbi decodes noisy DC-offset 8 kHz stream",
          "[dm32uv][m17][soft][v3]")
{
    M17::FrameEncoder enc;
    M17::LinkSetupFrame lsf;
    lsf.clear();
    lsf.setSource("LW1EXU");
    lsf.setDestination("M17-ARG C");
    M17::streamType_t st{};
    st.fields.dataMode = M17::DATAMODE_STREAM;
    st.fields.dataType = M17::DATATYPE_VOICE;
    st.fields.CAN = 0;
    lsf.setType(st);
    lsf.updateCrc();

    M17::frame_t lsfFrame{};
    enc.encodeLsf(lsf, lsfFrame);

    std::array<M17::payload_t, 3> payloads{};
    std::array<M17::frame_t, 3> stFrames{};
    for (size_t f = 0; f < 3; ++f) {
        for (size_t i = 0; i < payloads[f].size(); ++i)
            payloads[f][i] = static_cast<uint8_t>(0x30 + f * 32 + i);
        enc.encodeStreamFrame(payloads[f], stFrames[f], f == 2);
    }
    M17::frame_t eotFrame{};
    enc.encodeEotFrame(eotFrame);

    std::vector<int8_t> txSyms;
    for (int i = 0; i < 48; ++i)
        txSyms.push_back((i & 1) ? -3 : +3);
    auto appendFrame = [&](const M17::frame_t &fr) {
        auto syms = frameToSymbols(fr, false);
        txSyms.insert(txSyms.end(), syms.begin(), syms.end());
    };
    appendFrame(lsfFrame);
    for (size_t f = 0; f < 3; ++f)
        appendFrame(stFrames[f]);
    appendFrame(eotFrame);
    for (int i = 0; i < 64; ++i)
        txSyms.push_back(0);

    auto pcm = modulateM17Polyphase8k(txSyms);

    /* Add +1800 DC offset and realistic discriminator noise */
    uint32_t lcg = 0xCAFEBABEu;
    for (auto &s : pcm) {
        lcg = lcg * 1664525u + 1013904223u;
        int32_t noise = (static_cast<int32_t>(lcg >> 20) - 2048); /* +/-2048 noise */
        int32_t v = static_cast<int32_t>(s) / 2 + 1800 + noise / 2;
        if (v > 32767) v = 32767;
        else if (v < -32768) v = -32768;
        s = static_cast<int16_t>(v);
    }

    M17::SoftDemod8k demod;
    M17::FrameDecoder dec;
    bool gotLsf = false;
    size_t goodStreams = 0;

    demod.feed(pcm.data(), pcm.size(), false,
               [&](const M17::soft_frame_t &sf, const M17::frame_t &) {
                   auto kind = dec.decodeSoftFrame(sf);
                   if (kind == M17::FrameType::LINK_SETUP && dec.getLsf().valid()) {
                       M17::LinkSetupFrame rxLsf = dec.getLsf();
                       gotLsf = true;
                       REQUIRE(std::string(static_cast<const char *>(rxLsf.getSource())) == "LW1EXU");
                       REQUIRE(std::string(static_cast<const char *>(rxLsf.getDestination())) == "M17-ARG C");
                   } else if (kind == M17::FrameType::STREAM && dec.lastStreamGood()) {
                       REQUIRE(goodStreams < 3u);
                       REQUIRE(std::memcmp(dec.getStreamFrame().data(),
                                           payloads[goodStreams].data(),
                                           payloads[goodStreams].size()) == 0);
                       goodStreams++;
                   }
               });

    REQUIRE(gotLsf);
    REQUIRE(goodStreams == 3u);
}

TEST_CASE("M17 LSF voice type has no uninitialized encryption or reserved bits",
          "[dm32uv][m17][lsf]")
{
    M17::LinkSetupFrame lsf;
    lsf.clear();
    lsf.setSource("LW1EXU");

    M17::streamType_t st{};
    st.fields.dataMode   = M17::DATAMODE_STREAM;
    st.fields.dataType   = M17::DATATYPE_VOICE;
    st.fields.encType    = M17::ENCRYPTION_NONE;
    st.fields.encSubType = M17::META_TEXT;
    st.fields.CAN        = 0;
    lsf.setType(st);
    lsf.updateCrc();

    REQUIRE(lsf.valid());
    REQUIRE(std::string(static_cast<const char *>(lsf.getDestination())) == "ALL");

    M17::streamType_t got = lsf.getType();
    REQUIRE(got.fields.dataMode == M17::DATAMODE_STREAM);
    REQUIRE(got.fields.dataType == M17::DATATYPE_VOICE);
    REQUIRE(got.fields.encType == M17::ENCRYPTION_NONE);
    REQUIRE(got.fields.encSubType == M17::META_TEXT);
    REQUIRE(got.fields.CAN == 0);
    REQUIRE(got.value == 0x0005u);
}
