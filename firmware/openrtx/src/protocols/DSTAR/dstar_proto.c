/*
 * SPDX-FileCopyrightText: Copyright 2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 *
 * Clean-room JARL D-STAR STD 7.0 protocol layer with soft-decision Viterbi.
 */
#include "dstar_proto.h"
#include <string.h>

#define TRELLIS_STEPS  (DSTAR_HEADER_WITH_FCS * 8u + 2u) /* 330 bits -> 660 coded */
#define CONV_STATES    4u
#define INTERLEAVE_R   24u

const uint8_t dstar_data_sync[DSTAR_SLOW_BYTES] = { 0x55u, 0x2Du, 0x16u };
const uint8_t dstar_eot_pattern[DSTAR_EOT_BYTES] = {
    0x55u, 0x55u, 0x55u, 0x55u, 0xC8u, 0x7Au
};

static const uint8_t slow_xor_mask[DSTAR_SLOW_BYTES] = { 0x70u, 0x4Fu, 0x93u };

/* JARL STD 7.0 Appendix 2: 24-row matrix interleaver.
 * Rows 0..11 hold 28 bits; rows 12..23 hold 27 bits. Total = 660 bits. */
static unsigned interleave_pos(unsigned codedIdx)
{
    unsigned row = codedIdx % INTERLEAVE_R;
    unsigned col = codedIdx / INTERLEAVE_R;
    return row * 27u + (row < 12u ? row : 12u) + col;
}

static inline uint8_t get_bit_lsb(const uint8_t *buf, unsigned idx)
{
    return (uint8_t)((buf[idx >> 3] >> (idx & 7u)) & 1u);
}

static inline void set_bit_lsb(uint8_t *buf, unsigned idx, uint8_t v)
{
    if (v)
        buf[idx >> 3] |= (uint8_t)(1u << (idx & 7u));
}

/* Rate 1/2, K=3 convolutional step: G1 = 111 (in ^ s0 ^ s1), G2 = 101 (in ^ s1) */
static inline uint8_t conv_step(uint8_t state, uint8_t inBit)
{
    uint8_t s0 = state & 1u;
    uint8_t s1 = (state >> 1) & 1u;
    uint8_t g1 = inBit ^ s0 ^ s1;
    uint8_t g2 = inBit ^ s1;
    return (uint8_t)(g1 | (g2 << 1));
}

/* PRBS x^7 + x^4 + 1 (seed 0x7F) bit generator */
static void prbs_generate(uint8_t out[DSTAR_HEADER_BITS])
{
    uint8_t reg = 0x7Fu;
    for (unsigned i = 0; i < DSTAR_HEADER_BITS; ++i) {
        uint8_t fb = (uint8_t)(((reg >> 6) ^ (reg >> 3)) & 1u);
        out[i] = fb;
        reg = (uint8_t)(((reg << 1) | fb) & 0x7Fu);
    }
}

uint16_t dstar_crc16(const uint8_t *data, size_t len)
{
    uint16_t crc = 0xFFFFu;
    for (size_t i = 0; i < len; ++i) {
        crc ^= data[i];
        for (unsigned b = 0; b < 8u; ++b) {
            crc = (crc & 1u) ? (uint16_t)((crc >> 1) ^ 0x8408u)
                             : (uint16_t)(crc >> 1);
        }
    }
    return (uint16_t)(crc ^ 0xFFFFu);
}

void dstar_header_pack(const dstar_header_t *hdr, uint8_t raw[DSTAR_HEADER_WITH_FCS])
{
    memcpy(raw, hdr, DSTAR_HEADER_BYTES);
    uint16_t fcs = dstar_crc16(raw, DSTAR_HEADER_BYTES);
    raw[DSTAR_HEADER_BYTES]      = (uint8_t)(fcs & 0xFFu);
    raw[DSTAR_HEADER_BYTES + 1u] = (uint8_t)(fcs >> 8);
}

void dstar_header_encode(const dstar_header_t *hdr, uint8_t air[DSTAR_HEADER_AIR_BYTES])
{
    uint8_t raw[DSTAR_HEADER_WITH_FCS];
    uint8_t prbs[DSTAR_HEADER_BITS];
    dstar_header_pack(hdr, raw);
    prbs_generate(prbs);

    memset(air, 0, DSTAR_HEADER_AIR_BYTES);
    uint8_t state = 0u;
    for (unsigned i = 0; i < TRELLIS_STEPS; ++i) {
        uint8_t inBit = (i < DSTAR_HEADER_WITH_FCS * 8u) ? get_bit_lsb(raw, i) : 0u;
        uint8_t pair  = conv_step(state, inBit);
        unsigned p0   = interleave_pos(2u * i);
        unsigned p1   = interleave_pos(2u * i + 1u);
        set_bit_lsb(air, p0, (uint8_t)((pair & 1u) ^ prbs[p0]));
        set_bit_lsb(air, p1, (uint8_t)(((pair >> 1) & 1u) ^ prbs[p1]));
        state = (uint8_t)(((state << 1) | inBit) & 3u);
    }
}

bool dstar_header_decode_soft(const int8_t llr[DSTAR_HEADER_BITS], dstar_header_t *hdr)
{
    uint8_t prbs[DSTAR_HEADER_BITS];
    prbs_generate(prbs);

    /* Descramble soft LLRs (flip sign where PRBS bit == 1) */
    int8_t ds[DSTAR_HEADER_BITS];
    for (unsigned i = 0; i < DSTAR_HEADER_BITS; ++i) {
        int32_t v = llr[i];
        if (v < -127) v = -127;
        ds[i] = prbs[i] ? (int8_t)(-v) : (int8_t)v;
    }

    /* Soft-decision Viterbi maximizing correlation sum (or equivalently
     * minimizing soft Euclidean distance: cost = |exp - rx|). */
    const int32_t NEG_INF = -100000000;
    int32_t metric[CONV_STATES] = { 0, NEG_INF, NEG_INF, NEG_INF };
    uint8_t surv[TRELLIS_STEPS];

    for (unsigned i = 0; i < TRELLIS_STEPS; ++i) {
        int32_t s0 = ds[interleave_pos(2u * i)];
        int32_t s1 = ds[interleave_pos(2u * i + 1u)];

        int32_t next[CONV_STATES];
        uint8_t pickHigh = 0u;
        for (uint8_t st = 0; st < CONV_STATES; ++st) {
            uint8_t lo = (uint8_t)(st >> 1);
            uint8_t hi = (uint8_t)(lo | 2u);
            uint8_t inBit = st & 1u;

            uint8_t pLo = conv_step(lo, inBit);
            int32_t bmLo = ((pLo & 1u) ? s0 : -s0) + ((pLo & 2u) ? s1 : -s1);
            int32_t mLo = metric[lo] + bmLo;

            uint8_t pHi = conv_step(hi, inBit);
            int32_t bmHi = ((pHi & 1u) ? s0 : -s0) + ((pHi & 2u) ? s1 : -s1);
            int32_t mHi = metric[hi] + bmHi;

            if (mHi > mLo) {
                next[st] = mHi;
                pickHigh |= (uint8_t)(1u << st);
            } else {
                next[st] = mLo;
            }
        }
        memcpy(metric, next, sizeof(metric));
        surv[i] = pickHigh;
    }

    /* Traceback from state 0 (2 flush tail zeros guarantee final state 0) */
    uint8_t raw[DSTAR_HEADER_WITH_FCS];
    memset(raw, 0, sizeof(raw));
    uint8_t state = 0u;
    for (unsigned i = TRELLIS_STEPS; i-- > 0;) {
        if (i < DSTAR_HEADER_WITH_FCS * 8u)
            set_bit_lsb(raw, i, state & 1u);
        uint8_t fromHi = (uint8_t)((surv[i] >> state) & 1u);
        state = (uint8_t)((state >> 1) | (fromHi << 1));
    }

    uint16_t rxFcs = (uint16_t)raw[DSTAR_HEADER_BYTES]
                   | ((uint16_t)raw[DSTAR_HEADER_BYTES + 1u] << 8);
    if (dstar_crc16(raw, DSTAR_HEADER_BYTES) != rxFcs)
        return false;

    memcpy(hdr, raw, DSTAR_HEADER_BYTES);
    return true;
}

bool dstar_header_decode_hard(const uint8_t air[DSTAR_HEADER_AIR_BYTES], dstar_header_t *hdr)
{
    int8_t llr[DSTAR_HEADER_BITS];
    for (unsigned i = 0; i < DSTAR_HEADER_BITS; ++i)
        llr[i] = get_bit_lsb(air, i) ? 64 : -64;
    return dstar_header_decode_soft(llr, hdr);
}

void dstar_build_open_burst(const dstar_header_t *hdr, uint8_t out[DSTAR_OPEN_BYTES])
{
    uint8_t air[DSTAR_HEADER_AIR_BYTES];
    memset(out, 0, DSTAR_OPEN_BYTES);
    /* Bit sync pattern: 1,0,1,0... (0x55 LSB-first) */
    memset(out, 0x55, DSTAR_PREAMBLE_BITS / 8u);

    /* 15-bit frame sync pattern: 111011001010000 (MSB first = 0x7650 >> 0) */
    const uint16_t fsync = 0x7650u;
    for (unsigned i = 0; i < DSTAR_FSYNC_BITS; ++i) {
        uint8_t b = (uint8_t)((fsync >> (DSTAR_FSYNC_BITS - 1u - i)) & 1u);
        set_bit_lsb(out, DSTAR_PREAMBLE_BITS + i, b);
    }

    dstar_header_encode(hdr, air);
    for (unsigned i = 0; i < DSTAR_HEADER_BITS; ++i) {
        set_bit_lsb(out, DSTAR_PREAMBLE_BITS + DSTAR_FSYNC_BITS + i,
                    get_bit_lsb(air, i));
    }
}

void dstar_dv_frame_encode(uint8_t out[DSTAR_FRAME_BYTES],
                           const uint8_t voice[DSTAR_VOICE_BYTES],
                           const uint8_t slow[DSTAR_SLOW_BYTES],
                           uint8_t seq)
{
    memcpy(out, voice, DSTAR_VOICE_BYTES);
    if ((seq % DSTAR_SUPERFRAME_LEN) == 0u) {
        memcpy(out + DSTAR_VOICE_BYTES, dstar_data_sync, DSTAR_SLOW_BYTES);
        return;
    }
    for (unsigned i = 0; i < DSTAR_SLOW_BYTES; ++i)
        out[DSTAR_VOICE_BYTES + i] = (uint8_t)(slow[i] ^ slow_xor_mask[i]);
}

bool dstar_dv_frame_decode(const uint8_t frame[DSTAR_FRAME_BYTES],
                           uint8_t voice[DSTAR_VOICE_BYTES],
                           uint8_t slow[DSTAR_SLOW_BYTES])
{
    memcpy(voice, frame, DSTAR_VOICE_BYTES);
    bool isSync = (memcmp(frame + DSTAR_VOICE_BYTES, dstar_data_sync, DSTAR_SLOW_BYTES) == 0);
    for (unsigned i = 0; i < DSTAR_SLOW_BYTES; ++i)
        slow[i] = isSync ? 0u : (uint8_t)(frame[DSTAR_VOICE_BYTES + i] ^ slow_xor_mask[i]);
    return isSync;
}

void dstar_slow_tx_init(dstar_slow_tx_t *st, const dstar_header_t *hdr, const char *msg)
{
    memset(st, 0, sizeof(*st));
    dstar_header_pack(hdr, st->headerRaw);
    if (msg != NULL && msg[0] != '\0') {
        size_t len = strnlen(msg, DSTAR_MSG_MAX);
        memcpy(st->message, msg, len);
        while (len < DSTAR_MSG_MAX)
            st->message[len++] = ' ';
        st->message[DSTAR_MSG_MAX] = '\0';
    }
}

void dstar_slow_tx_next(dstar_slow_tx_t *st, uint8_t slow[DSTAR_SLOW_BYTES], uint8_t *seqOut)
{
    uint8_t seq = st->seq;
    if (seqOut != NULL)
        *seqOut = seq;

    memset(slow, 0x66, DSTAR_SLOW_BYTES);

    if (seq > 0u && seq < DSTAR_SUPERFRAME_LEN) {
        unsigned pairIdx = (unsigned)(seq - 1u) / 2u; /* 0..9 */
        bool firstHalf = ((seq & 1u) != 0u);
        uint8_t block[6] = { 0x66u, 0x66u, 0x66u, 0x66u, 0x66u, 0x66u };

        bool sendMsg = (st->message[0] != '\0') && ((st->cycle & 1u) == 0u);
        if (sendMsg) {
            if (pairIdx < 4u) {
                block[0] = (uint8_t)(0x40u | pairIdx);
                memcpy(block + 1, st->message + pairIdx * 5u, 5u);
            }
        } else {
            /* Repeat radio header in slow-data (9 pairs = 41 bytes) so late-entry
             * receivers (including Icom ID-51) recover callsign even if initial
             * RF header was missed! */
            unsigned offset = pairIdx * 5u;
            if (offset < DSTAR_HEADER_WITH_FCS) {
                unsigned cnt = DSTAR_HEADER_WITH_FCS - offset;
                if (cnt > 5u) cnt = 5u;
                block[0] = (uint8_t)(0x50u | cnt);
                memcpy(block + 1, st->headerRaw + offset, cnt);
            }
        }
        memcpy(slow, firstHalf ? block : (block + 3), DSTAR_SLOW_BYTES);
    }

    if (++st->seq >= DSTAR_SUPERFRAME_LEN) {
        st->seq = 0u;
        st->cycle++;
    }
}

void dstar_slow_rx_init(dstar_slow_rx_t *st)
{
    memset(st, 0, sizeof(*st));
}

void dstar_slow_rx_sync(dstar_slow_rx_t *st)
{
    st->haveFirst = false;
    st->hdrUsed = 0u;
}

void dstar_slow_rx_push(dstar_slow_rx_t *st,
                        uint8_t seq,
                        const uint8_t slow[DSTAR_SLOW_BYTES],
                        bool *gotMsg, char msgOut[DSTAR_MSG_MAX + 1u],
                        bool *gotHdr, dstar_header_t *hdrOut)
{
    if (gotMsg != NULL) *gotMsg = false;
    if (gotHdr != NULL) *gotHdr = false;
    if (seq == 0u || seq >= DSTAR_SUPERFRAME_LEN)
        return;

    if ((seq & 1u) != 0u) {
        memcpy(st->slowFirst, slow, DSTAR_SLOW_BYTES);
        st->haveFirst = true;
        return;
    }
    if (!st->haveFirst)
        return;
    st->haveFirst = false;

    uint8_t block[6];
    memcpy(block, st->slowFirst, 3u);
    memcpy(block + 3, slow, 3u);

    uint8_t tag = block[0];
    uint8_t hi  = tag & 0xF0u;
    uint8_t lo  = tag & 0x0Fu;

    if (hi == 0x40u && lo < 4u) {
        memcpy(st->msgBuf + lo * 5u, block + 1, 5u);
        st->msgMask |= (uint8_t)(1u << lo);
        if (st->msgMask == 0x0Fu && gotMsg != NULL && msgOut != NULL) {
            dstar_copy_trimmed(msgOut, DSTAR_MSG_MAX + 1u, st->msgBuf, DSTAR_MSG_MAX);
            *gotMsg = true;
            st->msgMask = 0u;
        }
    } else if (hi == 0x50u && lo >= 1u && lo <= 5u) {
        unsigned offset = (unsigned)((seq - 2u) / 2u) * 5u;
        unsigned rem = (offset < DSTAR_HEADER_WITH_FCS)
                     ? (DSTAR_HEADER_WITH_FCS - offset) : 0u;
        unsigned expect = (rem < 5u) ? rem : 5u;
        if (offset != st->hdrUsed || lo != expect || expect == 0u) {
            st->hdrUsed = 0u;
            return;
        }
        memcpy(st->hdrBuf + offset, block + 1, lo);
        st->hdrUsed = (uint8_t)(st->hdrUsed + lo);
        if (st->hdrUsed == DSTAR_HEADER_WITH_FCS) {
            uint16_t rxFcs = (uint16_t)st->hdrBuf[DSTAR_HEADER_BYTES]
                           | ((uint16_t)st->hdrBuf[DSTAR_HEADER_BYTES + 1u] << 8);
            if (dstar_crc16(st->hdrBuf, DSTAR_HEADER_BYTES) == rxFcs
                && !(st->hdrBuf[0] & 0x80u)) {
                if (hdrOut != NULL)
                    memcpy(hdrOut, st->hdrBuf, DSTAR_HEADER_BYTES);
                if (gotHdr != NULL)
                    *gotHdr = true;
            }
            st->hdrUsed = 0u;
        }
    }
}

void dstar_pad_field(uint8_t *dst, size_t n, const char *src, const char *fallback)
{
    const char *s = (src != NULL && src[0] != '\0') ? src : fallback;
    size_t slen = (s != NULL) ? strlen(s) : 0u;
    for (size_t i = 0; i < n; ++i) {
        char c = (i < slen) ? s[i] : ' ';
        if (c >= 'a' && c <= 'z')
            c = (char)(c - 'a' + 'A');
        dst[i] = (uint8_t)c;
    }
}

void dstar_normalize_repeater(char out[9], const char *typed)
{
    memset(out, 0, 9u);
    if (typed == NULL)
        return;

    /* '_' is the empty-field cursor of the text editor */
    while (*typed == ' ' || *typed == '_')
        typed++;

    size_t len = strlen(typed);
    while (len > 0u && typed[len - 1u] == ' ')
        len--;

    if (len >= 3u && typed[len - 2u] == ' ') {
        char mod = typed[len - 1u];
        if (mod >= 'a' && mod <= 'z')
            mod = (char)(mod - 'a' + 'A');
        if (mod >= 'A' && mod <= 'Z') {
            size_t callLen = len - 1u;
            while (callLen > 0u && typed[callLen - 1u] == ' ')
                callLen--;
            if (callLen > 7u)
                callLen = 7u;
            memset(out, ' ', 7u);
            memcpy(out, typed, callLen);
            out[7] = mod;
            return;
        }
    }

    memcpy(out, typed, (len > 8u) ? 8u : len);
}

void dstar_format_repeater(uint8_t dst[8], const char *configured,
                           const char *fallbackCall, char defaultMod)
{
    memset(dst, ' ', 8u);
    const char *src = (configured != NULL && configured[0] != '\0')
                    ? configured : fallbackCall;
    if (src == NULL || src[0] == '\0')
        src = "N0CALL";

    char clean[9] = { 0 };
    size_t len = 0u;
    for (size_t i = 0; src[i] != '\0' && len < 8u; ++i) {
        char c = src[i];
        if (c >= 'a' && c <= 'z')
            c = (char)(c - 'a' + 'A');
        clean[len++] = c;
    }
    while (len > 0u && clean[len - 1u] == ' ')
        len--;

    char mod = defaultMod;
    if (configured != NULL && configured[0] != '\0' && len >= 2u) {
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
        dst[i] = (uint8_t)clean[i];
    dst[7] = (uint8_t)mod;
}

bool dstar_is_gateway_cmd(const char *ur)
{
    if (ur == NULL || strlen(ur) < 8u)
        return false;
    char c = ur[7];
    if (c >= 'a' && c <= 'z')
        c = (char)(c - 'a' + 'A');
    return (c == 'L' || c == 'U' || c == 'I' || c == 'E');
}

void dstar_copy_trimmed(char *dst, size_t dstLen, const uint8_t *src, size_t n)
{
    if (dstLen == 0u)
        return;
    size_t len = (n < (dstLen - 1u)) ? n : (dstLen - 1u);
    for (size_t i = 0; i < len; ++i) {
        uint8_t c = src[i];
        dst[i] = (c >= 0x20u && c <= 0x7Eu) ? (char)c : ' ';
    }
    dst[len] = '\0';
    while (len > 0u && dst[len - 1u] == ' ')
        dst[--len] = '\0';
}
