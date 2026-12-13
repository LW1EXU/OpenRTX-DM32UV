/*
 * SPDX-License-Identifier: GPL-3.0-or-later
 *
 * Banco de pruebas M17 y D-Star (host Linux) para el DM-32UV.
 *
 * Cadena simulada, de punta a punta:
 *   TX  -> trama real del firmware (M17 FrameEncoder / D-Star dv_frame+dv_stream)
 *          modulada con (a) un modulador de REFERENCIA como el de otras radios
 *          (M17: RRC a=0.5 largo; D-Star: GMSK BT=0.5) o (b) la tabla polifásica
 *          del FM-RAM del DM-32UV (lo que transmite este handy).
 *   RF  -> FM complejo a 48 kHz: desviación, corrimiento de frecuencia, ruido
 *          blanco complejo a una C/N dada (en 12.5 kHz), filtro de FI,
 *          discriminador (ángulo), decimación a 8 kHz (~ HR_C7000 RX RAM) con
 *          error de reloj de muestreo.
 *   RX  -> los demoduladores reales del firmware: M17 SoftDemod8k + FrameDecoder,
 *          D-Star air_softmodem + dstar_stream + AMBE wire FEC.
 *
 * Uso:  banco_digital [m17|dstar|tx|todo] [transmisiones]
 */
#include <cmath>
#include <complex>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <algorithm>
#include <string>
#include <vector>

#include "protocols/M17/Constants.hpp"
#include "protocols/M17/FrameDecoder.hpp"
#include "protocols/M17/FrameEncoder.hpp"
#include "protocols/M17/LinkSetupFrame.hpp"
#include "protocols/M17/SoftDemod8k.hpp"

#include <chrono>
extern "C" {
#include "dstar/ambe2400.h"
#include "air/air_softmodem.h"
#include "dstar/ambe_wire.h"
#include "dstar/dv_frame.h"
#include "dstar/dv_stream.h"
}

using cplx = std::complex<double>;
static const double FS = 48000.0;      /* simulación RF */
static const int UP = 6;                /* 48k / 8k */

/* ---------------------------------------------------------------- utilidades */
static uint64_t rngState = 0x9E3779B97F4A7C15ull;
static double urand()
{
    rngState ^= rngState << 13; rngState ^= rngState >> 7; rngState ^= rngState << 17;
    return ((rngState >> 11) + 0.5) / 9007199254740992.0;
}
static double grand()
{
    return std::sqrt(-2.0 * std::log(urand())) * std::cos(2.0 * M_PI * urand());
}

static std::vector<double> lowpassFir(double fc, int ntaps)
{
    std::vector<double> h(ntaps);
    double sum = 0;
    for (int n = 0; n < ntaps; n++) {
        double m = n - (ntaps - 1) / 2.0;
        double v = (m == 0) ? 2 * fc / FS : std::sin(2 * M_PI * fc / FS * m) / (M_PI * m);
        v *= 0.54 - 0.46 * std::cos(2 * M_PI * n / (ntaps - 1));
        h[n] = v; sum += v;
    }
    for (auto &v : h) v /= sum;
    return h;
}

/* --------------------------------------------- modulación (frecuencia en Hz) */
/* tabla polifásica del FM-RAM del DM-32UV (copiada de hrc7000_dm32.cpp) */
static const int16_t m17_rrc_pulse[5][8] = {
    { -6, -102, 8, 1271, 4957, -802, 44, 92 },
    { 59, -82, -410, 3164, 3164, -410, -82, 59 },
    { 92, 44, -802, 4957, 1271, 8, -102, -6 },
    { 57, 193, -814, 6033, -146, 219, -30, -50 },
    { -30, 219, -146, 6030, -814, 193, 57, -48 },
};
static const int16_t gmsk_pulse_bt45[5][8] = {
    { 0, 0, 460, 5012, 9358, 1373, 17, 0 },
    { 0, 3, 831, 7277, 7277, 831, 3, 0 },
    { 0, 17, 1373, 9358, 5012, 460, 0, 0 },
    { 0, 72, 2160, 10482, 3295, 212, 0, 0 },
    { 0, 212, 3295, 10482, 2160, 72, 0, 0 },
};

/* tabla bt50 actual del firmware (variante de placa B) */
static const int16_t gmsk_pulse_bt50[5][8] = {
    { 0, 1, 8191, 8191, 1, 0, 0, 0 },
    { 0, 21, 12673, 3690, 0, 0, 0, 0 },
    { 0, 193, 15116, 1075, 0, 0, 0, 0 },
    { 0, 1075, 15116, 193, 0, 0, 0, 0 },
    { 0, 3690, 12673, 21, 0, 0, 0, 0 },
};
/* PROPUESTA: GMSK BT=0.5 con la misma geometría polifásica que la tabla M17
 * (desfasajes por fila -3.7/-3.5/-3.3/-3.1/-2.9 símbolos, ajustados por mínimos
 * cuadrados contra m17_rrc_pulse), ganancia DC 16384 por fila. */
static const int16_t gmsk_pulse_bt50_ok[5][8] = {
    { 0, 0, 0, 3690, 12673, 21, 0, 0 },
    { 0, 0, 1, 8191, 8191, 1, 0, 0 },
    { 0, 0, 21, 12673, 3690, 0, 0, 0 },
    { 0, 0, 193, 15116, 1075, 0, 0, 0 },
    { 0, 0, 1075, 15116, 193, 0, 0, 0 },
};

/* FM-RAM del handy: 8 kHz, 5 muestras cada 3 símbolos; luego interpolado a 48 kHz.
 * fullScaleHz = desviación que corresponde a +16384. */
static std::vector<double> modFmRam(const std::vector<int8_t> &syms, const int16_t (*pulse)[8],
                                    double fullScaleHz)
{
    std::vector<double> s8;
    int8_t hist[8] = { 0 };
    unsigned phase = 0; size_t idx = 0;
    size_t total = ((syms.size() + 16) * 5) / 3;
    for (size_t i = 0; i < total; i++) {
        if (phase < 3u) {
            for (unsigned k = 7; k > 0; k--) hist[k] = hist[k - 1];
            hist[0] = (idx < syms.size()) ? syms[idx++] : 0;
        }
        int32_t acc = 0;
        for (unsigned k = 0; k < 8; k++) acc += hist[k] * pulse[phase][k];
        if (acc > 32767) acc = 32767; else if (acc < -32768) acc = -32768;
        s8.push_back(acc * fullScaleHz / 16384.0);
        phase = (phase < 2u) ? phase + 3u : phase - 2u;
    }
    /* el DAC del HR_C7000 mantiene + filtra: interpolación con LPF 3.6 kHz */
    std::vector<double> up(s8.size() * UP, 0.0);
    for (size_t i = 0; i < s8.size(); i++) up[i * UP] = s8[i] * UP;
    auto h = lowpassFir(3600, 97);
    std::vector<double> out(up.size(), 0.0);
    for (size_t i = 0; i < up.size(); i++) {
        double a = 0;
        for (size_t k = 0; k < h.size() && k <= i; k++) a += up[i - k] * h[k];
        out[i] = a;
    }
    return out;
}

/* Referencia M17: RRC a=0.5, 10 muestras/símbolo, 16 símbolos de largo,
 * ganancia DC = 1 por símbolo -> +3 = devOuterHz */
static std::vector<double> modRefM17(const std::vector<int8_t> &syms, double devOuterHz)
{
    const int sps = 10, span = 16, nt = sps * span + 1;
    const double a = 0.5;
    std::vector<double> h(nt);
    double sum = 0;
    for (int n = 0; n < nt; n++) {
        double t = (n - (nt - 1) / 2.0) / sps, v;
        if (std::fabs(t) < 1e-9) v = 1 - a + 4 * a / M_PI;
        else if (std::fabs(std::fabs(t) - 1 / (4 * a)) < 1e-9)
            v = a / std::sqrt(2.0) * ((1 + 2 / M_PI) * std::sin(M_PI / (4 * a)) + (1 - 2 / M_PI) * std::cos(M_PI / (4 * a)));
        else v = (std::sin(M_PI * t * (1 - a)) + 4 * a * t * std::cos(M_PI * t * (1 + a))) / (M_PI * t * (1 - (4 * a * t) * (4 * a * t)));
        h[n] = v; sum += v;
    }
    for (auto &v : h) v *= sps / sum;
    std::vector<double> imp((syms.size() + span) * sps, 0.0);
    for (size_t i = 0; i < syms.size(); i++) imp[i * sps] = syms[i];
    std::vector<double> out(imp.size(), 0.0);
    for (size_t i = 0; i < imp.size(); i++) {
        double acc = 0;
        for (int k = 0; k < nt && (size_t)k <= i; k++) acc += imp[i - k] * h[k];
        out[i] = acc * devOuterHz / 3.0;
    }
    return out;
}

/* Referencia D-Star: GMSK BT=0.5, 10 muestras/bit, h=0.5 -> +/-1200 Hz */
static std::vector<double> modRefGmsk(const std::vector<int8_t> &syms, double devHz, double bt)
{
    const int sps = 10;
    const int nt = 4 * sps + 1;
    double sigma = std::sqrt(std::log(2.0)) / (2 * M_PI * bt) * sps;
    std::vector<double> g(nt);
    double sum = 0;
    for (int n = 0; n < nt; n++) { double t = n - (nt - 1) / 2.0; g[n] = std::exp(-t * t / (2 * sigma * sigma)); sum += g[n]; }
    for (auto &v : g) v /= sum;
    std::vector<double> nrz((syms.size() + 8) * sps, 0.0);
    for (size_t i = 0; i < syms.size(); i++)
        for (int k = 0; k < sps; k++) nrz[i * sps + k] = syms[i];
    std::vector<double> out(nrz.size(), 0.0);
    for (size_t i = 0; i < nrz.size(); i++) {
        double acc = 0;
        for (int k = 0; k < nt && (size_t)k <= i; k++) acc += nrz[i - k] * g[k];
        out[i] = acc * devHz;
    }
    return out;
}

/* ------------------------------------------------------------- canal + RX FM */
struct Canal {
    double cnrDb = 40;      /* C/N en 12.5 kHz */
    double offsetHz = 0;    /* error de frecuencia TX-RX */
    double clockPpm = 0;    /* error del reloj de muestreo del RX */
    double ifBwHz = 6250;   /* mitad del ancho de FI (FD6818: 12.5k -> 6250, 25k -> 12500) */
    double countsPerKhz = 4000; /* escala del discriminador (medida en campo: ~4000) */
    double devScale = 1.0;  /* error de desviación del TX */
};

static std::vector<int16_t> canalFm(const std::vector<double> &fHz, const Canal &c)
{
    const size_t n = fHz.size() + 4800;
    std::vector<cplx> z(n);
    double ph = urand() * 2 * M_PI;
    /* potencia de ruido complejo total = (FS/12500) * N12.5 ; N12.5 = 10^(-CNR/10) */
    double nStd = std::sqrt(std::pow(10.0, -c.cnrDb / 10.0) * FS / 12500.0 / 2.0);
    for (size_t i = 0; i < n; i++) {
        double f = ((i >= 2400 && i - 2400 < fHz.size()) ? fHz[i - 2400] * c.devScale : 0.0) + c.offsetHz;
        ph += 2 * M_PI * f / FS;
        z[i] = std::polar(1.0, ph) + cplx(grand() * nStd, grand() * nStd);
    }
    auto hif = lowpassFir(c.ifBwHz, 63);
    std::vector<cplx> zf(n);
    for (size_t i = 0; i < n; i++) {
        cplx a(0, 0);
        for (size_t k = 0; k < hif.size() && k <= i; k++) a += z[i - k] * hif[k];
        zf[i] = a;
    }
    std::vector<double> d(n, 0.0);
    for (size_t i = 1; i < n; i++) d[i] = std::arg(zf[i] * std::conj(zf[i - 1])) * FS / (2 * M_PI);
    auto haf = lowpassFir(3600, 63);
    std::vector<double> df(n, 0.0);
    for (size_t i = 0; i < n; i++) {
        double a = 0;
        for (size_t k = 0; k < haf.size() && k <= i; k++) a += d[i - k] * haf[k];
        df[i] = a;
    }
    /* decimación a 8 kHz con error de reloj (interpolación lineal) */
    std::vector<int16_t> out;
    double step = UP * (1.0 + c.clockPpm * 1e-6);
    for (double t = 0; t < n - 1; t += step) {
        size_t i = (size_t)t; double fr = t - i;
        double v = (df[i] * (1 - fr) + df[i + 1] * fr) * c.countsPerKhz / 1000.0;
        if (v > 32767) v = 32767; else if (v < -32768) v = -32768;
        out.push_back((int16_t)std::lrint(v));
    }
    return out;
}

/* -------------------------------------------------------------------- M17 */
static std::vector<int8_t> frameToSymbols(const M17::frame_t &frame)
{
    static constexpr int8_t map[4] = { +1, +3, -1, -3 };
    std::vector<int8_t> s;
    for (uint8_t b : frame)
        for (int sh = 6; sh >= 0; sh -= 2) s.push_back(map[(b >> sh) & 3]);
    return s;
}

struct ResM17 { int tx = 0, lsf = 0, frames = 0, framesOk = 0; };

static const int M17_FRAMES = 25; /* 1 s de voz */

static std::vector<int8_t> m17Transmision(std::vector<M17::payload_t> &pays)
{
    M17::FrameEncoder enc;
    M17::LinkSetupFrame lsf;
    lsf.clear();
    lsf.setSource("LW1EXU");
    lsf.setDestination("ALL");
    M17::streamType_t st{};
    st.fields.dataMode = M17::DATAMODE_STREAM;
    st.fields.dataType = M17::DATATYPE_VOICE;
    lsf.setType(st);
    lsf.updateCrc();
    std::vector<int8_t> syms;
    for (int i = 0; i < 192; i++) syms.push_back((i & 1) ? -3 : 3); /* preámbulo 40 ms */
    M17::frame_t f{};
    enc.encodeLsf(lsf, f);
    auto a = frameToSymbols(f); syms.insert(syms.end(), a.begin(), a.end());
    pays.assign(M17_FRAMES, {});
    for (int k = 0; k < M17_FRAMES; k++) {
        for (size_t i = 0; i < pays[k].size(); i++) pays[k][i] = (uint8_t)(urand() * 256);
        enc.encodeStreamFrame(pays[k], f, k == M17_FRAMES - 1);
        a = frameToSymbols(f); syms.insert(syms.end(), a.begin(), a.end());
    }
    enc.encodeEotFrame(f);
    a = frameToSymbols(f); syms.insert(syms.end(), a.begin(), a.end());
    for (int i = 0; i < 48; i++) syms.push_back(0);
    return syms;
}

static ResM17 probarM17(bool txHandy, const Canal &c, int ntx)
{
    ResM17 r;
    for (int t = 0; t < ntx; t++) {
        std::vector<M17::payload_t> pays;
        auto syms = m17Transmision(pays);
        /* tabla del handy: +3 -> 16384 = 2.4 kHz */
        auto f = txHandy ? modFmRam(syms, m17_rrc_pulse, 2400.0) : modRefM17(syms, 2400.0);
        auto pcm = canalFm(f, c);
        M17::SoftDemod8k demod;
        M17::FrameDecoder dec;
        bool gotLsf = false; int ok = 0, got = 0;
        demod.feed(pcm.data(), pcm.size(), false,
                   [&](const M17::soft_frame_t &sf, const M17::frame_t &) {
                       auto k = dec.decodeSoftFrame(sf);
                       M17::LinkSetupFrame l = dec.getLsf();
                       if (l.valid() && std::string(static_cast<const char *>(l.getSource())) == "LW1EXU")
                           gotLsf = true; /* por LSF directo o reconstruido del LICH */
                       if (k == M17::FrameType::STREAM) {
                           got++;
                           if (dec.lastStreamGood()) {
                               for (int j = 0; j < M17_FRAMES; j++)
                                   if (std::memcmp(dec.getStreamFrame().data(), pays[j].data(), pays[j].size()) == 0) { ok++; break; }
                           }
                       }
                   });
        r.tx++; r.lsf += gotLsf; r.frames += M17_FRAMES; r.framesOk += ok;
    }
    return r;
}

/* ------------------------------------------------------------------ D-Star */
static const air_profile_t dstarRxProfile = {
    4800u, 2u, AIR_SHAPE_GAUSS, 45u, 1200u, AIR_TIMING_CONTINUOUS, 0u, 0u,
    DSTAR_FRAME_BITS * DSTAR_SUPERFRAME_FRAMES, 0u, DSTAR_IDLE_DIBITS, 4u,
    {
        { 0u, 24u, 1u, AIR_SYNC_START_ONLY, 0, { 0xddu, 0xddu, 0xd5u, 0xd7u, 0xddu, 0xffu } },
        { 1u, 24u, 1u, AIR_SYNC_START_ONLY, 0, { 0x77u, 0x77u, 0x7fu, 0x7du, 0x77u, 0x55u } },
        { 2u, 24u, 1u, 0u, 0, { 0x77u, 0x77u, 0x75u, 0xdfu, 0xd7u, 0x7fu } },
        { 3u, 24u, 1u, 0u, 0, { 0xddu, 0xddu, 0xdfu, 0x75u, 0x7du, 0xd5u } },
    },
};

static const int DSTAR_FRAMES = 63; /* 3 supertramas = 1.26 s */
static const char *DSTAR_MSG = "PRUEBA BANCO DM32UV-";

struct RxDstar {
    air_softmodem_t modem;
    dstar_stream_t parser;
    int header = 0, headerOk = 0, voice = 0, voiceFecOk = 0, msgOk = 0;
    dstar_ambe_t *dec = nullptr;        /* con SALIDA_WAV: decodifica la voz */
    std::vector<int16_t> *audio = nullptr;
};

static void dsStart(const dstar_header_t *h, void *ctx)
{
    auto *r = static_cast<RxDstar *>(ctx);
    r->header++;
    if (h && std::memcmp(h->my, "LW1EXU  ", 8) == 0) r->headerOk++;
    if (h && getenv("VERMSG")) printf("  encabezado MY=[%.8s] UR=[%.8s]\n", (const char *)h->my, (const char *)h->ur);
}
static void dsLate(const dstar_header_t *h, void *ctx) { (void)h; (void)ctx; }
static void dsVoice(const uint8_t fr[DSTAR_VOICE_BYTES], void *ctx)
{
    auto *r = static_cast<RxDstar *>(ctx);
    uint8_t bits[DSTAR_AMBE_BITS];
    r->voice++;
    bool ok = dstar_ambe_wire_decode(fr, bits);
    if (ok) r->voiceFecOk++;
    if (r->dec) {
        int16_t pcm[160];
        dstar_ambe_decode(r->dec, ok ? bits : nullptr, pcm);
        r->audio->insert(r->audio->end(), pcm, pcm + 160);
    }
}
static void dsEnd(void *ctx) { (void)ctx; }
static void dsMsg(const char t[DSTAR_MESSAGE_CHARS + 1], void *ctx)
{
    auto *r = static_cast<RxDstar *>(ctx);
    if (std::strncmp(t, DSTAR_MSG, DSTAR_MESSAGE_CHARS) == 0) r->msgOk = 1;
    else if (getenv("VERMSG")) printf("  mensaje recibido: [%s]\n", t);
}
static void dsChunk(const air_chunk_t *ch, void *ctx)
{
    auto *r = static_cast<RxDstar *>(ctx);
    if (!ch) return;
    if (ch->flags & (AIR_CHUNK_GAP | AIR_CHUNK_NO_SIGNAL)) {
        dstar_stream_reset(&r->parser);
        if (ch->flags & AIR_CHUNK_NO_SIGNAL) return;
    }
    for (uint16_t i = 0; i < ch->nsyms; ++i) {
        unsigned sym = (ch->hard[i >> 2] >> (6u - 2u * (i & 3u))) & 3u;
        dstar_stream_bit(&r->parser, (sym & 2u) ? 0u : 1u);
    }
}

static void pushBitsLsb(std::vector<int8_t> &out, const uint8_t *bytes, size_t nbits)
{
    for (size_t b = 0; b < nbits; b++) out.push_back(((bytes[b >> 3] >> (b & 7)) & 1) ? 1 : -1);
}

static std::vector<int8_t> dstarTransmision(int8_t pol)
{
    static const uint8_t silence[DSTAR_VOICE_BYTES] = { 0x9e, 0x8d, 0x32, 0x88, 0x26, 0x1a, 0x3f, 0x61, 0xe8 };
    dstar_header_t hdr;
    std::memset(&hdr, 0, sizeof hdr);
    std::memcpy(hdr.rpt2, "DIRECT  ", 8); std::memcpy(hdr.rpt1, "DIRECT  ", 8);
    std::memcpy(hdr.ur, "CQCQCQ  ", 8); std::memcpy(hdr.my, "LW1EXU  ", 8); std::memcpy(hdr.suffix, "DM32", 4);
    uint8_t slowHdr[DSTAR_HEADER_WITH_FCS];
    dstar_header_pack(&hdr, slowHdr);
    dstar_tx_data_t data;
    std::memset(&data, 0, sizeof data);
    std::memcpy(data.message, DSTAR_MSG, DSTAR_MESSAGE_CHARS);
    std::vector<int8_t> s;
    uint8_t settle[72]; std::memset(settle, 0x55, sizeof settle);
    pushBitsLsb(s, settle, 576);
    uint8_t open[DSTAR_OPEN_BYTES];
    dstar_open_bits(&hdr, open);
    pushBitsLsb(s, open, DSTAR_OPEN_BITS);
    uint8_t seq = 0, cyc = 0;
    for (int k = 0; k < DSTAR_FRAMES; k++) {
        uint8_t slow[DSTAR_SLOW_DATA_BYTES], fr[DSTAR_FRAME_BYTES];
        dstar_slow_tx(slowHdr, &data, seq, cyc, slow);
        dstar_frame_encode(fr, silence, slow, seq);
        pushBitsLsb(s, fr, DSTAR_FRAME_BITS);
        if (++seq >= DSTAR_SUPERFRAME_FRAMES) { seq = 0; cyc++; }
    }
    pushBitsLsb(s, dstar_end, DSTAR_END_BITS);
    for (int i = 0; i < 64; i++) s.push_back((i & 1) ? 1 : -1);
    if (pol < 0) for (auto &v : s) v = (int8_t)-v;
    return s;
}

struct ResDs { int tx = 0, header = 0, voice = 0, fecOk = 0, msg = 0; };

static const int16_t (*dstarTabla)[8] = gmsk_pulse_bt45;
static ResDs probarDstar(bool txHandy, const Canal &c, int ntx, int8_t pol = 1)
{
    ResDs r;
    for (int t = 0; t < ntx; t++) {
        auto syms = dstarTransmision(pol);
        auto f = txHandy ? modFmRam(syms, dstarTabla, 1200.0) : modRefGmsk(syms, 1200.0, 0.5);
        auto pcm = canalFm(f, c);
        RxDstar *rx = new RxDstar();
        dstar_stream_ops_t ops = { dsStart, dsVoice, dsEnd, dsMsg, nullptr, dsLate };
        dstar_stream_init(&rx->parser, &ops, rx);
        air_softmodem_rx_open(&rx->modem, &dstarRxProfile, 8000u, 0u, dsChunk, rx);
        uint32_t tus = 0;
        for (size_t i = 0; i < pcm.size(); i += 256) {
            uint16_t m = (uint16_t)std::min<size_t>(256, pcm.size() - i);
            air_softmodem_rx(&rx->modem, pcm.data() + i, m, tus);
            tus += m * 125u;
        }
        r.tx++; r.header += (rx->headerOk > 0); r.voice += rx->voice; r.fecOk += rx->voiceFecOk; r.msg += rx->msgOk;
        delete rx;
    }
    return r;
}

/* ------------------------------------------------------------- calidad TX */
/* Ojo de la frecuencia instantánea (48 kHz, sin ruido) muestreada en el centro
 * de cada símbolo con el mejor retardo: apertura = min(|f|*signo)/nominal,
 * error RMS relativo al nivel ideal. Para M17 se mide tras el RRC del RX. */
static void ojo(const char *nombre, const std::vector<double> &f, const std::vector<int8_t> &syms,
                double sps, double nominalHz, int skip)
{
    double best = -1e9, bestRms = 0; int bestD = 0;
    for (int d = 0; d < (int)(sps * 24); d++) {
        double mn = 1e9, e2 = 0; int n = 0;
        for (size_t k = skip; k + skip < syms.size(); k++) {
            size_t pos = (size_t)(d + k * sps);
            if (pos >= f.size()) break;
            double v = f[pos] / nominalHz;
            double ideal = syms[k];
            double sgn = (ideal > 0) ? 1 : -1;
            /* para 4 niveles: distancia al umbral más cercano en unidades de símbolo */
            double marg = (std::fabs(ideal) > 2) ? (v * sgn - 2.0) : (1.0 - std::fabs(v - ideal));
            if (std::fabs(ideal) <= 1 && std::fabs(ideal) > 0 && syms.size() && nominalHz < 2000) marg = v * sgn;
            mn = std::min(mn, marg);
            e2 += (v - ideal) * (v - ideal); n++;
        }
        if (mn > best) { best = mn; bestRms = std::sqrt(e2 / n); bestD = d; }
    }
    printf("  %-28s apertura del ojo %5.1f%%   error RMS %5.1f%%  (retardo %d)\n", nombre, best * 100, bestRms * 100, bestD);
}

static std::vector<double> rrcRx48k(const std::vector<double> &f)
{
    const int sps = 10, span = 16, nt = sps * span + 1; const double a = 0.5;
    std::vector<double> h(nt); double sum = 0;
    for (int n = 0; n < nt; n++) {
        double t = (n - (nt - 1) / 2.0) / sps, v;
        if (std::fabs(t) < 1e-9) v = 1 - a + 4 * a / M_PI;
        else if (std::fabs(std::fabs(t) - 1 / (4 * a)) < 1e-9)
            v = a / std::sqrt(2.0) * ((1 + 2 / M_PI) * std::sin(M_PI / (4 * a)) + (1 - 2 / M_PI) * std::cos(M_PI / (4 * a)));
        else v = (std::sin(M_PI * t * (1 - a)) + 4 * a * t * std::cos(M_PI * t * (1 + a))) / (M_PI * t * (1 - (4 * a * t) * (4 * a * t)));
        h[n] = v; sum += v;
    }
    std::vector<double> y(f.size(), 0.0);
    for (size_t i = 0; i < f.size(); i++) { double acc = 0; for (int k = 0; k < nt && (size_t)k <= i; k++) acc += f[i - k] * h[k]; y[i] = acc / sum; }
    return y;
}

static void calidadTx()
{
    printf("\n=== Calidad de la forma de onda TX (sin ruido) ===\n");
    std::vector<M17::payload_t> pays;
    auto ms = m17Transmision(pays);
    ojo("M17 referencia (tras RRC RX)", rrcRx48k(modRefM17(ms, 2400.0)), ms, 10, 800, 200);
    ojo("M17 handy FM-RAM (tras RRC)", rrcRx48k(modFmRam(ms, m17_rrc_pulse, 2400.0)), ms, 10, 800, 200);
    auto ds = dstarTransmision(1);
    ojo("D-Star ref GMSK BT0.5", modRefGmsk(ds, 1200.0, 0.5), ds, 10, 1200, 50);
    ojo("D-Star handy FM-RAM bt45", modFmRam(ds, gmsk_pulse_bt45, 1200.0), ds, 10, 1200, 50);
    ojo("D-Star handy FM-RAM bt50 (B)", modFmRam(ds, gmsk_pulse_bt50, 1200.0), ds, 10, 1200, 50);
    ojo("D-Star PROPUESTA bt50 ok", modFmRam(ds, gmsk_pulse_bt50_ok, 1200.0), ds, 10, 1200, 50);
}

/* --------------------------------------------------------------------- main */
static void tablaM17(int ntx)
{
    printf("\n=== M17 RX (SoftDemod8k + FrameDecoder del firmware), %d transmisiones de 1 s ===\n", ntx);
    printf("tramas de voz OK %% (indicativo recibido: LSF o LICH)   FI +/-12.5 kHz como en el handy\n");
    printf("C/N dB |  TX referencia    |  TX handy (FM-RAM)\n");
    for (int cnr = 24; cnr >= 4; cnr -= 2) {
        Canal c; c.cnrDb = cnr; c.ifBwHz = 12500;
        auto a = probarM17(false, c, ntx), b = probarM17(true, c, ntx);
        printf("%6d | %5.1f%% (%2d/%2d) | %5.1f%% (%2d/%2d)\n", cnr,
               100.0 * a.framesOk / a.frames, a.lsf, a.tx, 100.0 * b.framesOk / b.frames, b.lsf, b.tx);
    }
    printf("Ancho de FI cerca del umbral (TX referencia): C/N | FI +/-12.5k | FI +/-9k | FI +/-6.25k\n");
    for (int cnr = 10; cnr >= 4; cnr -= 2) {
        printf("  %3d |", cnr);
        for (double bw : { 12500.0, 9000.0, 6250.0 }) {
            Canal c; c.cnrDb = cnr; c.ifBwHz = bw;
            auto a = probarM17(false, c, ntx);
            printf("  %5.1f%% LSF %d/%d |", 100.0 * a.framesOk / a.frames, a.lsf, a.tx);
        }
        printf("\n");
    }
    printf("Efectos de canal a C/N 14 dB (TX referencia):\n");
    struct { const char *n; double off, ppm, dev; } cs[] = {
        { "ideal", 0, 0, 1 }, { "+1 kHz frec", 1000, 0, 1 }, { "-2 kHz frec", -2000, 0, 1 },
        { "reloj 50ppm", 0, 50, 1 }, { "reloj 500ppm", 0, 500, 1 }, { "reloj 0.2%", 0, 2000, 1 },
        { "reloj 0.5%", 0, 5000, 1 }, { "reloj +1%", 0, 10000, 1 }, { "desv 70%", 0, 0, 0.7 }, { "desv 130%", 0, 0, 1.3 } };
    for (auto &e : cs) {
        Canal c; c.cnrDb = 14; c.ifBwHz = 12500; c.offsetHz = e.off; c.clockPpm = e.ppm; c.devScale = e.dev;
        auto a = probarM17(false, c, ntx);
        printf("  %-12s %5.1f%% (LSF %d/%d)\n", e.n, 100.0 * a.framesOk / a.frames, a.lsf, a.tx);
    }
}

static void tablaDstar(int ntx)
{
    printf("\n=== D-Star RX (air_softmodem + dstar_stream + FEC AMBE del firmware), %d transmisiones de 1.3 s ===\n", ntx);
    int8_t pol = 1;
    {
        Canal c; c.cnrDb = 30;
        auto a = probarDstar(false, c, 1, 1), b = probarDstar(false, c, 1, -1);
        pol = (b.fecOk > a.fecOk) ? -1 : 1;
        printf("polaridad de bits que decodifica: %s (normal %d/%d, invertida %d/%d tramas)\n",
               pol > 0 ? "normal" : "INVERTIDA", a.fecOk, DSTAR_FRAMES, b.fecOk, DSTAR_FRAMES);
    }
    printf("voz FEC OK %% (encabezado / mensaje)   FI +/-6.25 kHz como en el handy\n");
    printf("C/N dB | referencia GMSK | handy bt45 actual | handy bt50(B) actual | PROPUESTA bt50 ok\n");
    for (int cnr = 24; cnr >= 4; cnr -= 2) {
        Canal c; c.cnrDb = cnr; c.ifBwHz = 6250;
        ResDs r[4];
        r[0] = probarDstar(false, c, ntx, pol);
        dstarTabla = gmsk_pulse_bt45;    r[1] = probarDstar(true, c, ntx, pol);
        dstarTabla = gmsk_pulse_bt50;    r[2] = probarDstar(true, c, ntx, pol);
        dstarTabla = gmsk_pulse_bt50_ok; r[3] = probarDstar(true, c, ntx, pol);
        printf("%6d |", cnr);
        for (auto &x : r) printf("  %5.1f%% hdr%2d/%-2d |", 100.0 * x.fecOk / (x.tx * DSTAR_FRAMES), x.header, x.tx);
        printf("\n");
    }
    printf("Efectos de canal a C/N 14 dB (TX referencia):\n");
    struct { const char *n; double off, ppm, dev, bw; } cs[] = {
        { "ideal", 0, 0, 1, 6250 }, { "+1 kHz frec", 1000, 0, 1, 6250 }, { "-2 kHz frec", -2000, 0, 1, 6250 },
        { "reloj 50ppm", 0, 50, 1, 6250 }, { "reloj 100ppm", 0, 100, 1, 6250 }, { "reloj 200ppm", 0, 200, 1, 6250 },
        { "reloj 500ppm", 0, 500, 1, 6250 }, { "reloj 0.5%", 0, 5000, 1, 6250 }, { "reloj +1%", 0, 10000, 1, 6250 },
        { "reloj +2.5%", 0, 25000, 1, 6250 }, { "desv 70%", 0, 0, 0.7, 6250 },
        { "desv 130%", 0, 0, 1.3, 6250 }, { "FI +/-12.5k", 0, 0, 1, 12500 } };
    for (auto &e : cs) {
        Canal c; c.cnrDb = 14; c.offsetHz = e.off; c.clockPpm = e.ppm; c.devScale = e.dev; c.ifBwHz = e.bw;
        auto a = probarDstar(false, c, ntx, pol);
        printf("  %-12s %5.1f%% (hdr %d msg %d)/%d\n", e.n, 100.0 * a.fecOk / (a.tx * DSTAR_FRAMES), a.header, a.msg, a.tx);
    }
}

/* ------------------------------------------------------------ vocoder D-Star */
/* Vocal sintética: tren de pulsos glotales a f0 (con jitter leve) por 3
 * resonadores de formantes. Se codifica/decodifica con el AMBE 2400 del
 * firmware y se compara el pitch (autocorrelación) de entrada y salida. */
static std::vector<int16_t> vocal(double f0, double secs, double amp)
{
    const double fs = 8000;
    size_t n = (size_t)(secs * fs);
    std::vector<double> x(n, 0.0);
    double ph = 0;
    for (size_t i = 0; i < n; i++) {
        double f = f0 * (1 + 0.04 * std::sin(2 * M_PI * 3 * i / fs));
        ph += f / fs;
        if (ph >= 1) { ph -= 1; x[i] = 1.0; }
    }
    double F[3] = { 700, 1220, 2600 }, B[3] = { 90, 110, 160 };
    for (int k = 0; k < 3; k++) {
        double r = std::exp(-M_PI * B[k] / fs), th = 2 * M_PI * F[k] / fs;
        double a1 = 2 * r * std::cos(th), a2 = -r * r, y1 = 0, y2 = 0;
        for (size_t i = 0; i < n; i++) { double y = x[i] + a1 * y1 + a2 * y2; y2 = y1; y1 = y; x[i] = y; }
    }
    double pk = 0; for (double v : x) pk = std::max(pk, std::fabs(v));
    std::vector<int16_t> o(n);
    for (size_t i = 0; i < n; i++) o[i] = (int16_t)std::lrint(x[i] / pk * amp);
    return o;
}

static double pitchHz(const std::vector<int16_t> &x, size_t from, size_t len)
{
    double best = -1; int bl = 0;
    for (int lag = 20; lag <= 160; lag++) {
        double num = 0, d1 = 0, d2 = 0;
        for (size_t i = from; i < from + len && i + lag < x.size(); i++) {
            num += (double)x[i] * x[i + lag]; d1 += (double)x[i] * x[i]; d2 += (double)x[i + lag] * x[i + lag];
        }
        double r = num / std::sqrt(d1 * d2 + 1e-9);
        if (r > best) { best = r; bl = lag; }
    }
    return 8000.0 / bl;
}

static void tablaVocoder()
{
    printf("\n=== Vocoder D-Star AMBE 2400 del firmware: pitch de entrada vs salida ===\n");
    printf("f0 entrada | nivel | pitch medido entrada | salida (mediana por ventana) | tiempo codif. por trama (host)\n");
    for (double f0 : { 85.0, 110.0, 140.0, 180.0, 230.0 }) {
        for (double amp : { 3000.0, 16000.0 }) {
            auto in = vocal(f0, 2.0, amp);
            dstar_ambe_t enc, dec;
            dstar_ambe_reset(&enc); dstar_ambe_reset(&dec);
            std::vector<int16_t> out;
            double encUs = 0; int frames = 0;
            for (size_t i = 0; i + 160 <= in.size(); i += 160) {
                uint8_t bits[DSTAR_AMBE_BITS], wire[DSTAR_VOICE_BYTES], bits2[DSTAR_AMBE_BITS];
                auto t0 = std::chrono::steady_clock::now();
                dstar_ambe_encode(&enc, in.data() + i, bits);
                encUs += std::chrono::duration<double, std::micro>(std::chrono::steady_clock::now() - t0).count();
                frames++;
                dstar_ambe_wire_encode(bits, wire);
                bool ok = dstar_ambe_wire_decode(wire, bits2);
                int16_t pcm[160];
                dstar_ambe_decode(&dec, ok ? bits2 : nullptr, pcm);
                out.insert(out.end(), pcm, pcm + 160);
            }
            std::vector<double> po;
            for (size_t w = 2400; w + 800 < out.size(); w += 800) po.push_back(pitchHz(out, w, 800));
            std::sort(po.begin(), po.end());
            double pin = pitchHz(in, 4000, 800);
            double pout = po.empty() ? 0 : po[po.size() / 2];
            printf("  %5.0f Hz  | %5.0f | %6.1f Hz | %6.1f Hz  (%+5.1f%%) | %6.1f us\n", f0, amp, pin, pout,
                   100.0 * (pout / pin - 1), encUs / frames);
        }
    }
}

/* Decodifica una captura real (s16le 8 kHz) con los receptores del firmware */
static std::vector<int16_t> leerRaw(const char *path)
{
    std::vector<int16_t> v;
    FILE *f = std::fopen(path, "rb");
    if (!f) { std::perror(path); return v; }
    int16_t b[512]; size_t n;
    while ((n = std::fread(b, 2, 512, f)) > 0) v.insert(v.end(), b, b + n);
    std::fclose(f);
    return v;
}

static void archivoM17(const char *path)
{
    auto pcm = leerRaw(path);
    for (int inv = 0; inv < 2; inv++) {
        M17::SoftDemod8k demod; M17::FrameDecoder dec;
        int lsf = 0, st = 0, ok = 0; std::string src;
        demod.feed(pcm.data(), pcm.size(), inv != 0, [&](const M17::soft_frame_t &sf, const M17::frame_t &) {
            auto k = dec.decodeSoftFrame(sf);
            M17::LinkSetupFrame l = dec.getLsf();
            if (l.valid()) { lsf++; src = static_cast<const char *>(l.getSource()); }
            if (k == M17::FrameType::STREAM) { st++; ok += dec.lastStreamGood(); }
        });
        printf("M17 %s: tramas %d (OK %d), LSF válido %d veces, origen [%s]\n",
               inv ? "invertido" : "normal", st, ok, lsf, src.c_str());
    }
}

static void archivoDstar(const char *path)
{
    auto pcm = leerRaw(path);
    RxDstar *rx = new RxDstar();
    dstar_stream_ops_t ops = { dsStart, dsVoice, dsEnd, dsMsg, nullptr, dsLate };
    dstar_stream_init(&rx->parser, &ops, rx);
    air_softmodem_rx_open(&rx->modem, &dstarRxProfile, 8000u, 0u, dsChunk, rx);
    const char *wav = getenv("SALIDA_WAV");
    std::vector<int16_t> audio;
    if (wav) {
        rx->dec = new dstar_ambe_t;
        dstar_ambe_reset(rx->dec);
        rx->audio = &audio;
    }
    uint32_t tus = 0;
    for (size_t i = 0; i < pcm.size(); i += 256) {
        uint16_t m = (uint16_t)std::min<size_t>(256, pcm.size() - i);
        air_softmodem_rx(&rx->modem, pcm.data() + i, m, tus);
        tus += m * 125u;
    }
    if (wav) {
        FILE *f = fopen(wav, "wb");
        uint32_t n = (uint32_t)audio.size(), db = n * 2u, r = 8000u, br = 16000u, c36 = 36u + db, c16 = 16u;
        uint16_t pcmf = 1u, ch = 1u, ba = 2u, bps = 16u;
        fwrite("RIFF", 1, 4, f); fwrite(&c36, 4, 1, f); fwrite("WAVEfmt ", 1, 8, f);
        fwrite(&c16, 4, 1, f); fwrite(&pcmf, 2, 1, f); fwrite(&ch, 2, 1, f); fwrite(&r, 4, 1, f);
        fwrite(&br, 4, 1, f); fwrite(&ba, 2, 1, f); fwrite(&bps, 2, 1, f);
        fwrite("data", 1, 4, f); fwrite(&db, 4, 1, f); fwrite(audio.data(), 2, n, f); fclose(f);
        delete rx->dec;
    }
    printf("D-Star: encabezados %d, tramas de voz %d (FEC OK %d)\n", rx->header, rx->voice, rx->voiceFecOk);
    delete rx;
}

int main(int argc, char **argv)
{
    std::string modo = argc > 1 ? argv[1] : "todo";
    if (modo == "generar" && argc > 4) { /* generar m17|dstar archivo ppm [cnr] */
        Canal c; c.clockPpm = std::atof(argv[4]); c.cnrDb = argc > 5 ? std::atof(argv[5]) : 20;
        std::vector<double> f;
        if (std::string(argv[2]) == "m17") { std::vector<M17::payload_t> p; c.ifBwHz = 12500; f = modRefM17(m17Transmision(p), 2400.0); }
        else f = modRefGmsk(dstarTransmision(1), 1200.0, 0.5);
        auto pcm = canalFm(f, c);
        FILE *o = std::fopen(argv[3], "wb"); std::fwrite(pcm.data(), 2, pcm.size(), o); std::fclose(o);
        return 0;
    }
    if (modo == "archivo-m17" && argc > 2) { archivoM17(argv[2]); return 0; }
    if (modo == "archivo-dstar" && argc > 2) { setenv("VERMSG", "1", 1); archivoDstar(argv[2]); return 0; }
    int ntx = argc > 2 ? std::atoi(argv[2]) : 10;
    if (modo == "m17" || modo == "todo") tablaM17(ntx);
    if (modo == "dstar" || modo == "todo") tablaDstar(ntx);
    if (modo == "tx" || modo == "todo") calidadTx();
    if (modo == "vocoder" || modo == "todo") tablaVocoder();
    return 0;
}
