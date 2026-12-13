/*
 * SPDX-FileCopyrightText: Copyright 2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 *
 * Clean-room 8 kHz 4FSK soft-symbol demodulator for M17 (4800 sym/s).
 * Uses fractional Catmull-Rom cubic interpolation (5/3 samples/symbol),
 * least-squares syncword gain/DC fitting with 1/6-sample timing refinement,
 * per-frame decision-directed 4-level re-leveling, and a 3-tap ISI equalizer.
 */
#ifndef M17_SOFT_DEMOD_8K_HPP
#define M17_SOFT_DEMOD_8K_HPP

#include <array>
#include <cstdint>
#include <cstring>
#include "protocols/M17/Constants.hpp"
#include "protocols/M17/Datatypes.hpp"

namespace M17
{

using soft_frame_t = std::array<int8_t, FRAME_SYMBOLS>;

class SoftDemod8k
{
public:
    SoftDemod8k()
    {
        reset();
    }

    void reset()
    {
        std::memset(ring, 0, sizeof(ring));
        ringCount = 0u;
        dcSlow = 0;
        huntT = 4 << Q;
        locked = false;
        candValid = false;
        candT = 0;
        candErr = 0;
        candG = 0;
        candDc = 0;
        frameT0 = 0;
        symPos = 0u;
        gainQ8 = 0;
        dcOff = 0;
        misses = 0u;
        confirmed = false;
        frameReady = false;
        eofSeen = false;
        softOut.fill(0);
        hardOut.fill(0);
    }

    bool isLocked() const
    {
        return locked;
    }

    bool hasFrame() const
    {
        return frameReady;
    }

    const soft_frame_t &takeSoftFrame()
    {
        frameReady = false;
        return softOut;
    }

    const frame_t &getHardFrame() const
    {
        return hardOut;
    }

    /* Feed 8 kHz signed 16-bit flat discriminator samples.
     * Returns true whenever a full 192-symbol soft frame is ready. */
    bool processSamples(const int16_t *samples, size_t count, bool invertPhase = false)
    {
        bool produced = false;
        for (size_t k = 0; k < count; ++k) {
            int32_t raw = invertPhase ? -static_cast<int32_t>(samples[k])
                                      : static_cast<int32_t>(samples[k]);
            int32_t s = raw >> 1; /* keep within +/-16384 for 32-bit cubic math */
            ring[ringCount & RING_MASK] = s;
            ringCount++;
            dcSlow += ((s << 8) - dcSlow) >> 10;

            /* Step hunt/track incrementally every 16 samples to keep latency low
             * and guarantee we never overwrite a completed frame before returning it. */
            if (((k & 15u) == 15u) || (k + 1u == count)) {
                clampHuntWindow();
                if (!locked)
                    hunt();
                if (locked && track())
                    produced = true;
                if (!locked)
                    hunt();
                maybeRebase();
                if (produced) {
                    /* Feed remaining samples on next call if caller needs one frame
                     * at a time, or continue if using callback. Here we process all
                     * samples in a small batch; caller reads frames via processOneFrame. */
                }
            }
        }
        return produced || frameReady;
    }

    /* Process samples and invoke callback for every decoded 192-symbol soft frame. */
    template <typename Fn>
    void feed(const int16_t *samples, size_t count, bool invertPhase, Fn &&onFrame)
    {
        for (size_t k = 0; k < count; ++k) {
            int32_t raw = invertPhase ? -static_cast<int32_t>(samples[k])
                                      : static_cast<int32_t>(samples[k]);
            int32_t s = raw >> 1;
            ring[ringCount & RING_MASK] = s;
            ringCount++;
            dcSlow += ((s << 8) - dcSlow) >> 10;

            if (((k & 15u) == 15u) || (k + 1u == count)) {
                clampHuntWindow();
                if (!locked)
                    hunt();
                while (locked && track()) {
                    frameReady = false;
                    onFrame(softOut, hardOut);
                }
                if (!locked)
                    hunt();
                maybeRebase();
            }
        }
    }

private:
    static constexpr int Q = 12;
    static constexpr int32_t ONE = 1 << Q;
    static constexpr uint32_t RING_SIZE = 512u;
    static constexpr uint32_t RING_MASK = RING_SIZE - 1u;
    static constexpr int32_t FRAME_DT = 1310720; /* 192 * 5 / 3 * 4096 */
    static constexpr int32_t HUNT_STEP = 1365;   /* 1/3 sample in Q12 */
    static constexpr int32_t FINE_STEP = 683;    /* 1/6 sample in Q12 */
    static constexpr int TRACK_STEPS = 12;       /* +/-2 samples */
    static constexpr uint8_t MAX_MISSES = 3u;
    static constexpr int32_t GAIN_MIN = 80 << 8; /* Q8 per symbol unit */
    static constexpr int32_t HUNT_ERR_MAX = 56;  /* ~0.22 level^2 */
    static constexpr int32_t TRACK_ERR_MAX = 144;/* ~0.56 level^2 */
    static constexpr uint32_t REBASE_AT = 1u << 18;
    static constexpr uint32_t REBASE_BY = 1u << 17;

    static inline const int8_t *syncLsf()    { static constexpr int8_t p[8] = {  3,  3,  3,  3, -3, -3,  3, -3 }; return p; }
    static inline const int8_t *syncStream() { static constexpr int8_t p[8] = { -3, -3, -3, -3,  3,  3, -3,  3 }; return p; }
    static inline const int8_t *syncPacket() { static constexpr int8_t p[8] = {  3, -3,  3,  3, -3, -3, -3, -3 }; return p; }
    static inline const int8_t *syncEot()    { static constexpr int8_t p[8] = {  3,  3,  3,  3,  3,  3, -3,  3 }; return p; }

    int32_t ring[RING_SIZE];
    uint32_t ringCount;
    int32_t dcSlow;
    int32_t huntT;

    bool locked;
    bool candValid;
    int32_t candT;
    int32_t candErr;
    int32_t candG;
    int32_t candDc;

    int32_t frameT0;
    uint16_t symPos;
    int32_t frameVals[FRAME_SYMBOLS];
    int32_t workZ[FRAME_SYMBOLS];
    int32_t gainQ8;
    int32_t dcOff;
    uint8_t misses;
    bool confirmed;
    bool frameReady;
    bool eofSeen;

    soft_frame_t softOut;
    frame_t hardOut;

    static inline int32_t symTime(int32_t t0, int idx)
    {
        return t0 + (((idx * 5) << Q) / 3);
    }

    inline bool haveTime(int32_t t) const
    {
        int32_t need = (t >> Q) + 3;
        return (need >= 0) && (static_cast<uint32_t>(need) < ringCount);
    }

    inline int32_t interpAt(int32_t t) const
    {
        int32_t idx = t >> Q;
        int32_t u = (t & (ONE - 1)) >> (Q - 8); /* Q8 fraction */
        int32_t p0 = ring[static_cast<uint32_t>(idx - 1) & RING_MASK];
        int32_t p1 = ring[static_cast<uint32_t>(idx)     & RING_MASK];
        int32_t p2 = ring[static_cast<uint32_t>(idx + 1) & RING_MASK];
        int32_t p3 = ring[static_cast<uint32_t>(idx + 2) & RING_MASK];
        int32_t c3 = 3 * (p1 - p2) + p3 - p0;
        int32_t c2 = 2 * p0 - 5 * p1 + 4 * p2 - p3 + ((u * c3) >> 8);
        int32_t c1 = p2 - p0 + ((u * c2) >> 8);
        return p1 + ((u * c1) >> 9);
    }

    bool fitSync(int32_t t, const int8_t pat[8], int32_t maxErr,
                 int32_t &outG, int32_t &outDc, int32_t &outErr) const
    {
        int32_t v[8];
        int32_t sp = 0, spp = 0;
        int64_t sv = 0, spv = 0;
        for (int k = 0; k < 8; ++k) {
            v[k] = interpAt(symTime(t, k));
            sp += pat[k];
            spp += pat[k] * pat[k];
            sv += v[k];
            spv += static_cast<int64_t>(pat[k]) * v[k];
        }
        int64_t det = 8LL * spp - static_cast<int64_t>(sp) * sp;
        if (det <= 0)
            return false;

        int32_t g = static_cast<int32_t>(((8LL * spv - static_cast<int64_t>(sp) * sv) << 8) / det);
        if (g < GAIN_MIN)
            return false;

        int32_t dc = static_cast<int32_t>((sv * 256LL - static_cast<int64_t>(g) * sp) / (8LL * 256LL));
        int64_t e2 = 0;
        for (int k = 0; k < 8; ++k) {
            int32_t e = v[k] - ((g * pat[k]) >> 8) - dc;
            e2 += static_cast<int64_t>(e) * e;
        }
        int64_t gg = (static_cast<int64_t>(g) * g) >> 8;
        int32_t err = static_cast<int32_t>((e2 * 65536LL) / (((gg != 0) ? gg : 1LL) * 8LL));
        if (err >= maxErr)
            return false;

        outG = g;
        outDc = dc;
        outErr = err;
        return true;
    }

    int32_t eotErrorAt(int32_t t) const
    {
        int32_t gs = gainQ8 >> 8;
        if (gs <= 0)
            return 0x7FFFFFFF;
        int64_t e2 = 0;
        const int8_t *eotPat = syncEot();
        for (int k = 0; k < 8; ++k) {
            int32_t lv = (interpAt(symTime(t, k)) - dcOff) * 256 / gs;
            int32_t e = lv - eotPat[k] * 256;
            e2 += static_cast<int64_t>(e) * e;
        }
        return static_cast<int32_t>((e2 / 8LL) >> 8);
    }

    void clampHuntWindow()
    {
        if (ringCount > (RING_SIZE - 8u)) {
            int32_t oldest = static_cast<int32_t>(ringCount - RING_SIZE + 8u) << Q;
            if (!locked && (huntT < oldest)) {
                huntT = oldest;
                candValid = false;
            }
        }
    }

    void maybeRebase()
    {
        if (ringCount >= REBASE_AT) {
            ringCount -= REBASE_BY;
            int32_t shift = static_cast<int32_t>(REBASE_BY << Q);
            huntT -= shift;
            frameT0 -= shift;
            candT -= shift;
        }
    }

    void hunt()
    {
        while (!locked && haveTime(symTime(huntT, 7))) {
            int32_t t = huntT;
            huntT += HUNT_STEP;

            int32_t ref = dcSlow >> 8;
            int matches = 0;
            const int8_t *lsfPat = syncLsf();
            const int8_t *strPat = syncStream();
            for (int k = 0; k < 8; ++k) {
                uint32_t sIdx = static_cast<uint32_t>((symTime(t, k) + (ONE / 2)) >> Q);
                if ((ring[sIdx & RING_MASK] > ref) == (lsfPat[k] > 0))
                    matches++;
            }

            const int8_t *pat = (matches >= 7) ? lsfPat
                              : (matches <= 1) ? strPat : nullptr;
            int32_t g = 0, dc = 0, err = 0;
            if ((pat != nullptr) && fitSync(t, pat, HUNT_ERR_MAX, g, dc, err)) {
                if (!candValid || (err < candErr)) {
                    candValid = true;
                    candT = t;
                    candErr = err;
                    candG = g;
                    candDc = dc;
                }
            }

            if (candValid && ((t - candT) > (2 * ONE))) {
                for (int dir = -1; dir <= 1; dir += 2) {
                    int32_t tt = candT + dir * FINE_STEP;
                    for (int p = 0; p < 2; ++p) {
                        const int8_t *pp = (p == 0) ? lsfPat : strPat;
                        if (fitSync(tt, pp, HUNT_ERR_MAX, g, dc, err) && (err < candErr)) {
                            candT = tt;
                            candErr = err;
                            candG = g;
                            candDc = dc;
                        }
                    }
                }
                locked = true;
                frameT0 = candT;
                symPos = 0u;
                gainQ8 = candG;
                dcOff = candDc;
                misses = 0u;
                confirmed = false;
                candValid = false;
            }
        }
    }

    static void relevelAndEqualize(int32_t z[FRAME_SYMBOLS])
    {
        /* Decision-directed 4-level constellation adaptation */
        int32_t sum[4] = { 0, 0, 0, 0 };
        int32_t cnt[4] = { 0, 0, 0, 0 };
        for (size_t k = 0; k < FRAME_SYMBOLS; ++k) {
            int bin = (z[k] >= 512) ? 3 : (z[k] >= 0) ? 2 : (z[k] >= -512) ? 1 : 0;
            sum[bin] += z[k];
            cnt[bin]++;
        }
        int32_t m[4];
        for (int i = 0; i < 4; ++i)
            m[i] = (cnt[i] > 0) ? (sum[i] / cnt[i]) : ((2 * i - 3) * 256);

        int32_t tn = (m[0] + m[1]) / 2;
        int32_t t0 = (m[1] + m[2]) / 2;
        int32_t tp = (m[2] + m[3]) / 2;
        int32_t dPosOut = (m[3] - tp > 1) ? (m[3] - tp) : 1;
        int32_t dPosIn  = (tp - t0  > 1) ? (tp - t0)  : 1;
        int32_t dNegIn  = (t0 - tn  > 1) ? (t0 - tn)  : 1;
        int32_t dNegOut = (tn - m[0] > 1) ? (tn - m[0]) : 1;

        for (size_t k = 0; k < FRAME_SYMBOLS; ++k) {
            int32_t v = z[k];
            if (v >= tp)
                z[k] = 512 + ((v - tp) * 256) / dPosOut;
            else if (v >= t0)
                z[k] = ((v - t0) * 512) / dPosIn;
            else if (v >= tn)
                z[k] = -(((t0 - v) * 512) / dNegIn);
            else
                z[k] = -512 - ((tn - v) * 256) / dNegOut;
        }

        /* 3-tap mild ISI equalizer for 8 kHz discriminator rolloff */
        int32_t prev = z[0];
        for (size_t k = 1; k + 1 < FRAME_SYMBOLS; ++k) {
            int32_t cur = z[k];
            z[k] = (243 * cur - 13 * (prev + z[k + 1])) >> 8;
            prev = cur;
        }
    }

    void finishFrame()
    {
        int32_t *z = workZ;
        int32_t gs = gainQ8 >> 8;
        if (gs <= 0)
            gs = 1;
        for (size_t k = 0; k < FRAME_SYMBOLS; ++k)
            z[k] = ((frameVals[k] - dcOff) * 256) / gs;

        relevelAndEqualize(z);

        hardOut.fill(0);
        for (size_t k = 0; k < FRAME_SYMBOLS; ++k) {
            int32_t v = z[k] >> 4; /* 16 units per symbol level: +/-48 = +/-3 */
            if (v > 127) v = 127;
            else if (v < -127) v = -127;
            softOut[k] = static_cast<int8_t>(v);

            uint8_t dibit = (v >= 32) ? 1u : (v >= 0) ? 0u : (v >= -32) ? 2u : 3u;
            size_t bytePos = k >> 2;
            size_t shift = 6u - 2u * (k & 3u);
            hardOut[bytePos] |= static_cast<uint8_t>(dibit << shift);
        }
        frameReady = true;
    }

    bool track()
    {
        while (locked) {
            if (symPos < FRAME_SYMBOLS) {
                int32_t t = symTime(frameT0, symPos);
                if (!haveTime(t))
                    return false;
                frameVals[symPos++] = interpAt(t);
                if (symPos == FRAME_SYMBOLS) {
                    finishFrame();
                    return true;
                }
                continue;
            }

            int32_t tNext = frameT0 + FRAME_DT;
            if (!haveTime(symTime(tNext + TRACK_STEPS * FINE_STEP, 7)))
                return false;

            int32_t bestErr = TRACK_ERR_MAX;
            int32_t bestT = tNext;
            int32_t bestG = gainQ8;
            int32_t bestDc = dcOff;
            int bestKind = 0; /* 0 = none, 1 = stream, 2 = packet, 3 = eot */

            for (int s = -TRACK_STEPS; s <= TRACK_STEPS; ++s) {
                int32_t tt = tNext + s * FINE_STEP;
                int32_t g = 0, dc = 0, err = 0;
                if (fitSync(tt, syncStream(), TRACK_ERR_MAX, g, dc, err) && (err < bestErr)) {
                    bestErr = err; bestT = tt; bestG = g; bestDc = dc; bestKind = 1;
                }
                if (fitSync(tt, syncLsf(), TRACK_ERR_MAX, g, dc, err) && (err < bestErr)) {
                    bestErr = err; bestT = tt; bestG = g; bestDc = dc; bestKind = 1;
                }
                if (fitSync(tt, syncPacket(), TRACK_ERR_MAX, g, dc, err) && (err < bestErr)) {
                    bestErr = err; bestT = tt; bestG = g; bestDc = dc; bestKind = 2;
                }
                err = eotErrorAt(tt);
                if ((err < HUNT_ERR_MAX) && (err < bestErr)) {
                    bestErr = err; bestT = tt; bestG = gainQ8; bestDc = dcOff; bestKind = 3;
                }
            }

            if (bestKind != 0) {
                frameT0 = bestT;
                gainQ8 = (gainQ8 + bestG) / 2;
                dcOff = (dcOff + bestDc) / 2;
                misses = 0u;
                confirmed = true;
                if (bestKind == 3) {
                    /* Clean EOT detected -> unlock immediately */
                    locked = false;
                    candValid = false;
                    huntT = symTime(bestT, 8);
                    return false;
                }
            } else {
                frameT0 = tNext;
                if (!confirmed || (++misses > MAX_MISSES)) {
                    locked = false;
                    candValid = false;
                    huntT = tNext;
                    return false;
                }
            }
            symPos = 0u;
        }
        return false;
    }
};

} // namespace M17

#endif /* M17_SOFT_DEMOD_8K_HPP */
