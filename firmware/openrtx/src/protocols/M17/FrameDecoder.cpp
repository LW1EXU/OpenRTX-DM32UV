/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 * 
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include "protocols/M17/Golay.hpp"
#include "protocols/M17/FrameDecoder.hpp"
#include "protocols/M17/Interleaver.hpp"
#include "protocols/M17/Decorrelator.hpp"
#include "protocols/M17/CodePuncturing.hpp"
#include "protocols/M17/Constants.hpp"
#include "protocols/M17/Utils.hpp"
#include <algorithm>

using namespace M17;

FrameDecoder::FrameDecoder()
{
}

FrameDecoder::~FrameDecoder()
{
}

void FrameDecoder::reset()
{
    lsfSegmentMap = 0;
    lsf.clear();
    lsfFromLich.clear();
    streamFrame.clear();
    packetFrame.clear();
    streamGood = false;
}

FrameType FrameDecoder::decodeFrame(const frame_t &frame)
{
    std::array<uint8_t, 2> syncWord;
    std::array<uint8_t, 46> data;

    std::copy_n(frame.begin(), 2, syncWord.begin());
    std::copy(frame.begin() + 2, frame.end(), data.begin());

    // Re-correlating data is the same operation as decorrelating
    decorrelate(data);
    deinterleave(data);

    auto type = getFrameType(syncWord);

    switch (type) {
        case FrameType::LINK_SETUP:
            decodeLSF(data);
            break;

        case FrameType::STREAM:
            decodeStream(data);
            break;

        case FrameType::PACKET:
            decodePacket(data);
            break;

        case FrameType::EOT:
            break; // EOT conveys termination only; no payload to decode.

        default:
            break;
    }

    return type;
}

FrameType FrameDecoder::getFrameType(const std::array<uint8_t, 2> &syncWord)
{
    // Preamble
    FrameType type = FrameType::PREAMBLE;
    uint8_t minDistance = hammingDistance(syncWord[0], 0x77)
                        + hammingDistance(syncWord[1], 0x77);

    // Link setup frame
    uint8_t hammDistance = hammingDistance(syncWord[0], LSF_SYNC_WORD[0])
                         + hammingDistance(syncWord[1], LSF_SYNC_WORD[1]);

    if (hammDistance < minDistance) {
        type = FrameType::LINK_SETUP;
        minDistance = hammDistance;
    }

    // Stream frame
    hammDistance = hammingDistance(syncWord[0], STREAM_SYNC_WORD[0])
                 + hammingDistance(syncWord[1], STREAM_SYNC_WORD[1]);

    if (hammDistance < minDistance) {
        type = FrameType::STREAM;
        minDistance = hammDistance;
    }

    // Packet frame
    hammDistance = hammingDistance(syncWord[0], PACKET_SYNC_WORD[0])
                 + hammingDistance(syncWord[1], PACKET_SYNC_WORD[1]);

    if (hammDistance < minDistance) {
        type = FrameType::PACKET;
        minDistance = hammDistance;
    }

    // EOT frame
    hammDistance = hammingDistance(syncWord[0], EOT_SYNC_WORD[0])
                 + hammingDistance(syncWord[1], EOT_SYNC_WORD[1]);

    if (hammDistance < minDistance) {
        type = FrameType::EOT;
        minDistance = hammDistance;
    }

    // Check value of minimum hamming distance found, if exceeds the allowed
    // limit consider the frame as of unknown type.
    if (minDistance > MAX_SYNC_HAMM_DISTANCE) {
        type = FrameType::UNKNOWN;
    }

    return type;
}

void FrameDecoder::decodeLSF(const std::array<uint8_t, 46> &data)
{
    std::array<uint8_t, sizeof(LinkSetupFrame)> tmp;

    viterbi.decodePunctured(data, tmp, LSF_PUNCTURE);
    memcpy(&lsf.data, tmp.data(), tmp.size());
}

void FrameDecoder::decodePacket(const std::array<uint8_t, 46> &data)
{
    packetFrame.clear();

    // Extract and decode packet data
    std::array<uint8_t, PacketFrame::FRAME_SIZE> tmp;

    uint16_t bitErrs = viterbi.decodePunctured(data, tmp, PACKET_PUNCTURE);

    // Viterbi decoding of P3-punctured packets produces a 2-bit right shift:
    // encoding 26 bytes (208 bits) with flush gives 210 Viterbi steps → 420
    // coded bits, punctured by P3 to 368 bits (46 bytes). The 210-step decode
    // outputs 208 bits, leaving a 2-bit offset. Realign left 2 bits; the last
    // byte's low 2 bits become zero (spec reserved bits).
    for (size_t i = 0; i < tmp.size(); ++i) {
        uint8_t currentByte = tmp[i];
        uint8_t nextByte = (i < tmp.size() - 1) ? tmp[i + 1] : 0;

        tmp[i] = (currentByte << 2) | (nextByte >> 6);
    }

    if (bitErrs < MAX_VITERBI_ERRORS)
        memcpy(&packetFrame.frameData, tmp.data(), tmp.size());
}

void FrameDecoder::decodeStream(const std::array<uint8_t, 46> &data)
{
    // Extract and unpack the LICH segment contained at beginning of frame
    lich_t lich;
    std::array<uint8_t, 6> lsfSegment;

    std::copy_n(data.begin(), lich.size(), lich.begin());
    bool decodeOk = decodeLich(lsfSegment, lich);

    if (decodeOk) {
        // Append LICH segment
        uint8_t segmentNum = lsfSegment[5];
        uint8_t segmentSize = lsfSegment.size() - 1;
        uint8_t *ptr = reinterpret_cast<uint8_t *>(&lsfFromLich.data);
        ptr += segmentNum * segmentSize;
        memcpy(ptr, lsfSegment.data(), segmentSize);

        // Mark this segment as present
        lsfSegmentMap |= 1 << segmentNum;

        // Check if we have received all the six LICH segments
        if (lsfSegmentMap == 0x3F) {
            if (lsfFromLich.valid())
                lsf = lsfFromLich;
            lsfSegmentMap = 0;
            lsfFromLich.clear();
        }
    }

    // Extract and decode stream data
    std::array<uint8_t, 34> punctured;
    std::array<uint8_t, sizeof(StreamFrame)> tmp;

    auto begin = data.begin();
    begin += lich.size();
    std::copy(begin, data.end(), punctured.begin());

    // Skip payload copy if BER is too high to avoid audio artifacts
    uint16_t bitErrs = viterbi.decodePunctured(punctured, tmp, DATA_PUNCTURE);
    streamGood = (bitErrs < MAX_VITERBI_ERRORS);
    if (streamGood)
        memcpy(&streamFrame.frameData, tmp.data(), tmp.size());
}

static inline uint16_t clampSoft16(int32_t v)
{
    if (v <= 0)
        return 0u;
    if (v >= 65535)
        return 65535u;
    return static_cast<uint16_t>(v);
}

FrameType FrameDecoder::decodeSoftFrame(const std::array<int8_t, 192> &softSyms)
{
    /* Hard-slice first 8 symbols (syncword) for frame type identification */
    std::array<uint8_t, 2> syncWord = { 0u, 0u };
    for (size_t s = 0; s < 8u; ++s) {
        int v = softSyms[s];
        uint8_t dibit = (v >= 32) ? 1u : (v >= 0) ? 0u : (v >= -32) ? 2u : 3u;
        syncWord[s >> 2] |= static_cast<uint8_t>(dibit << (6u - 2u * (s & 3u)));
    }
    auto type = getFrameType(syncWord);
    if (type == FrameType::EOT || type == FrameType::PREAMBLE || type == FrameType::UNKNOWN)
        return type;

    /* Convert remaining 184 soft symbols -> 368 soft bit likelihoods [0..65535]
     * (0 = confident 0, 65535 = confident 1) and apply M17 PRBS decorrelation. */
    auto &rawSoft = rawSoftBuf;
    for (size_t s = 0; s < 184u; ++s) {
        int32_t v = softSyms[8u + s];
        int32_t av = (v < 0) ? -v : v;
        uint16_t msb = clampSoft16(32768 - v * 1024);
        uint16_t lsb = clampSoft16(32768 + (av - 32) * 2048);
        size_t b0 = 2u * s;
        size_t b1 = b0 + 1u;
        if ((sequence[b0 >> 3] >> (7u - (b0 & 7u))) & 1u)
            msb = static_cast<uint16_t>(65535u - msb);
        if ((sequence[b1 >> 3] >> (7u - (b1 & 7u))) & 1u)
            lsb = static_cast<uint16_t>(65535u - lsb);
        rawSoft[b0] = msb;
        rawSoft[b1] = lsb;
    }

    /* QPP de-interleave: P(i) = (45*i + 92*i^2) mod 368 */
    auto &softBits = softBitsBuf;
    for (size_t i = 0; i < 368u; ++i) {
        size_t idx = ((45u * i) + (92u * i * i)) % 368u;
        softBits[i] = rawSoft[idx];
    }

    if (type == FrameType::LINK_SETUP) {
        std::array<uint8_t, sizeof(LinkSetupFrame)> tmp;
        softViterbi.decodePunctured(softBits, tmp, LSF_PUNCTURE);
        memcpy(&lsf.data, tmp.data(), tmp.size());
    } else if (type == FrameType::STREAM) {
        /* Pack first 96 soft bits into hard LICH bytes for Golay(24,12) decode */
        lich_t lich{};
        for (size_t i = 0; i < 96u; ++i) {
            if (softBits[i] >= 32768u)
                lich[i >> 3] |= static_cast<uint8_t>(1u << (7u - (i & 7u)));
        }
        std::array<uint8_t, 6> lsfSegment;
        if (decodeLich(lsfSegment, lich)) {
            uint8_t segNum = lsfSegment[5];
            uint8_t segSize = static_cast<uint8_t>(lsfSegment.size() - 1u);
            uint8_t *ptr = reinterpret_cast<uint8_t *>(&lsfFromLich.data);
            ptr += segNum * segSize;
            memcpy(ptr, lsfSegment.data(), segSize);
            lsfSegmentMap |= static_cast<uint8_t>(1u << segNum);
            if (lsfSegmentMap == 0x3Fu) {
                if (lsfFromLich.valid())
                    lsf = lsfFromLich;
                lsfSegmentMap = 0;
                lsfFromLich.clear();
            }
        }

        auto &payloadSoft = payloadSoftBuf;
        std::copy(softBits.begin() + 96, softBits.end(), payloadSoft.begin());
        std::array<uint8_t, sizeof(StreamFrame)> tmp;
        uint32_t cost = softViterbi.decodePunctured(payloadSoft, tmp, DATA_PUNCTURE);
        streamGood = (cost < MAX_SOFT_STREAM_COST);
        if (streamGood)
            memcpy(&streamFrame.frameData, tmp.data(), tmp.size());
    } else if (type == FrameType::PACKET) {
        packetFrame.clear();
        std::array<uint8_t, PacketFrame::FRAME_SIZE> tmp;
        uint32_t cost = softViterbi.decodePunctured(softBits, tmp, PACKET_PUNCTURE);
        for (size_t i = 0; i < tmp.size(); ++i) {
            uint8_t cur = tmp[i];
            uint8_t nxt = (i + 1u < tmp.size()) ? tmp[i + 1u] : 0u;
            tmp[i] = static_cast<uint8_t>((cur << 2) | (nxt >> 6));
        }
        if (cost < MAX_SOFT_STREAM_COST)
            memcpy(&packetFrame.frameData, tmp.data(), tmp.size());
    }

    return type;
}

bool FrameDecoder::decodeLich(std::array<uint8_t, 6> &segment,
                              const lich_t &lich)
{
    /*
     * Extract and unpack the LICH segment contained in the frame header.
     * The LICH segment is composed of four blocks of Golay(24,12) encoded data
     * and carries five bytes of the original Link Setup Frame. The sixth byte
     * is the segment number, allowing to determine the correct position of the
     * segment when reassembling the LSF.
     *
     * NOTE: LICH data is stored in big-endian format, swap and shift after
     * memcpy convert it to little-endian.
     */

    segment.fill(0x00);

    size_t index = 0;
    uint32_t block = 0;

    for (size_t i = 0; i < 4; i++) {
        memcpy(&block, lich.data() + 3 * i, 3);
        block = __builtin_bswap32(block) >> 8;
        uint16_t decoded = golay24_decode(block);

        // Unrecoverable error, abort decoding
        if (decoded == 0xFFFF) {
            segment.fill(0x00);
            return false;
        }

        if (i & 1) {
            segment[index++] |= (decoded >> 8);     // upper 4 bits
            segment[index++] = (decoded & 0xFF);    // lower 8 bits
        } else {
            segment[index++] |= (decoded >> 4);     // upper 8 bits
            segment[index] = (decoded & 0x0F) << 4; // lower 4 bits
        }
    }

    // Last byte of the segment contains the segment number, shift left
    // by five when packing the LICH. The segment number must range between
    // zero and five.
    segment[5] >>= 5;

    if (segment[5] > 5)
        return false;

    return true;
}
