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
#include "protocols/APRS/aprs.h"
extern "C" {
#include "ambe2400.h"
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

TEST_CASE("D-Star MBE/AMBE-2400 vocoder encode/decode and native PLC concealment",
          "[dm32uv][dstar][mbe]")
{
    dstar_ambe_t enc{}, dec{};
    dstar_ambe_reset(&enc);
    dstar_ambe_reset(&dec);

    /* Feed 6 voiced 20 ms frames (300 Hz + 600 Hz speech-like harmonics) */
    int16_t pcmIn[MBE_FRAME_LEN];
    int16_t pcmOut[MBE_FRAME_LEN];
    uint8_t bits[DSTAR_AMBE_BITS];

    int64_t goodEnergy = 0;
    for (int f = 0; f < 6; f++) {
        for (int i = 0; i < MBE_FRAME_LEN; i++) {
            double t = static_cast<double>(f * MBE_FRAME_LEN + i) / 8000.0;
            double s = 12000.0 * std::sin(2.0 * M_PI * 220.0 * t)
                     +  6000.0 * std::sin(2.0 * M_PI * 440.0 * t);
            pcmIn[i] = static_cast<int16_t>(s);
        }
        dstar_ambe_encode(&enc, pcmIn, bits);
        dstar_ambe_decode(&dec, bits, pcmOut);
        if (f == 5) {
            for (int i = 0; i < MBE_FRAME_LEN; i++)
                goodEnergy += static_cast<int64_t>(pcmOut[i]) * pcmOut[i];
        }
    }
    REQUIRE(goodEnergy > 1000000LL);

    /* Now inject a lost frame (bits == nullptr -> native MBE PLC concealment) */
    int16_t plcOut[MBE_FRAME_LEN];
    dstar_ambe_decode(&dec, nullptr, plcOut);

    int64_t plcEnergy = 0;
    for (int i = 0; i < MBE_FRAME_LEN; i++)
        plcEnergy += static_cast<int64_t>(plcOut[i]) * plcOut[i];

    /* PLC must synthesize smooth non-zero concealed audio instead of hard-zero mute */
    REQUIRE(plcEnergy > 100000LL);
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
