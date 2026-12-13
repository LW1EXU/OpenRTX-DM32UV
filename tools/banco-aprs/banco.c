/*
 * SPDX-License-Identifier: GPL-3.0-or-later
 * Banco de pruebas APRS RX (host Linux): simula el canal real
 * (pre-énfasis TX, ruido FM, desvío de reloj/tonos, nivel, DC, 8 kHz int16)
 * y mide cuántos paquetes decodifica aprs_demodFeed() del firmware.
 * Uso: banco [wav_s16_8k]   (sin argumento corre la matriz sintética)
 */
#include "protocols/APRS/aprs.h"
#include "demod2.h"
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define FS_HI 48000.0
static unsigned long rng = 12345;
static double urand(void){ rng = rng*6364136223846793005UL+1442695040888963407UL; return ((rng>>11)&((1UL<<53)-1))/(double)(1UL<<53); }
static double grand(void){ double u=urand()+1e-12,v=urand(); return sqrt(-2*log(u))*cos(2*M_PI*v); }

static int decoded;
static int verbose;
static void cb(const aprsPacket_t *p, void *c){ (void)c; decoded++; if (verbose) printf("  PAQUETE %s>%s,%s:%s\n", p->src, p->dst, p->path, p->info); }

typedef struct {
    double snrDb;      /* SNR de audio (señal AFSK vs ruido en 0..4 kHz) */
    double baudPpm;    /* error de reloj TX en ppm */
    double toneOff;    /* corrimiento de tonos (Hz) */
    int    emph;       /* 0 plano, 1 pre-énfasis TX (+6 dB/oct, 530 us), 2 de-énfasis RX */
    double level;      /* pico int16 */
    double dc;         /* DC en cuentas */
    int    fmNoise;    /* 1 = ruido triangular (FM), 0 = blanco */
    double twistDb;    /* amplitud 2200 Hz relativa a 1200 Hz */
} chan_t;

/* genera un paquete por el canal y lo agrega a out (8 kHz int16) */
static size_t genPacket(const chan_t *ch, int16_t *out, size_t max, int seed)
{
    char info[96];
    snprintf(info, sizeof info, "!3436.12S/05822.45W>Prueba banco %04d OpenRTX", seed);
    uint8_t frame[APRS_MAX_FRAME_LEN];
    size_t fl = aprs_buildAx25Ui(frame, sizeof frame, "LW1EXU", 7, "APORTX", 0, "WIDE1", 1, info);
    static uint8_t bits[2048];
    size_t nb = aprs_encodeNrziBits(frame, fl, 30, 4, bits, sizeof(bits)*8);
    double baud = 1200.0*(1.0+ch->baudPpm*1e-6);
    double spb = FS_HI/baud;
    size_t nhi = (size_t)(nb*spb) + 4800;
    double *hi = calloc(nhi, sizeof(double));
    double ph = urand()*2*M_PI;
    for (size_t i = 0; i < nhi; i++) {
        size_t b = (size_t)(i/spb);
        if (b >= nb) { hi[i] = 0; continue; }
        int sp = (bits[b>>3]>>(b&7))&1;
        double f = (sp ? 2200.0 : 1200.0) + ch->toneOff;
        ph += 2*M_PI*f/FS_HI;
        hi[i] = sin(ph) * (sp ? pow(10.0, ch->twistDb/20.0) : 1.0);
    }
    /* énfasis: 1er orden, polo/cero a 300 Hz (tau 530 us) */
    if (ch->emph) {
        double tau = 530e-6, a = exp(-1.0/(FS_HI*tau)), y = 0, xp = 0;
        for (size_t i = 0; i < nhi; i++) {
            double x = hi[i];
            if (ch->emph == 1) { y = (x - a*xp) ; xp = x; hi[i] = y*4.0; }   /* diferenciador suave */
            else { y = a*y + (1-a)*x; hi[i] = y*3.0; }                       /* integrador */
        }
    }
    /* LPF 3.4 kHz (biquad x2) a señal y ruido por separado; SNR medido en banda */
    double fc = 3400.0/FS_HI, K = tan(M_PI*fc), q = 0.7071;
    double nrm = 1/(1+K/q+K*K), b0 = K*K*nrm, b1 = 2*b0, b2 = b0, a1 = 2*(K*K-1)*nrm, a2 = (1-K/q+K*K)*nrm;
    double *nz = calloc(nhi, sizeof(double));
    double prevN = 0;
    for (size_t i = 0; i < nhi; i++) { double n = grand(); nz[i] = ch->fmNoise ? (n - prevN) : n; prevN = n; }
    double *arr[2] = { hi, nz };
    for (int a = 0; a < 2; a++) {
        double z[2][2] = {{0}};
        for (size_t i = 0; i < nhi; i++) {
            double x = arr[a][i];
            for (int st = 0; st < 2; st++) { double y = b0*x + z[st][0]; z[st][0] = b1*x - a1*y + z[st][1]; z[st][1] = b2*x - a2*y; x = y; }
            arr[a][i] = x;
        }
    }
    double ps = 0, pn = 0; size_t cnt = 0;
    for (size_t i = 0; i < nhi; i++) { if (hi[i] != 0) { ps += hi[i]*hi[i]; cnt++; } pn += nz[i]*nz[i]; }
    ps /= (cnt ? cnt : 1); pn /= nhi;
    double gn = sqrt(ps/pn) * pow(10.0, -ch->snrDb/20.0);
    size_t o = 0;
    double peak = 0;
    for (size_t i = 0; i < nhi; i++) { hi[i] += nz[i]*gn; if (fabs(hi[i]) > peak) peak = fabs(hi[i]); }
    free(nz);
    for (size_t i = 0; i < nhi && o < max; i += 6) {
        double v = hi[i]/peak*ch->level + ch->dc;
        if (v > 32767) v = 32767; if (v < -32768) v = -32768;
        out[o++] = (int16_t)lrint(v);
    }
    free(hi);
    return o;
}

static aprsDemod_t dm;
static d2_t d2;
static int gOpts = -1, gSlices = 6;   /* -1 = demod actual del firmware */
static void cb2(const aprsPacket_t *p, void *c) { cb(p, c); }
static void feedAll(const int16_t *b, size_t n)
{
    for (size_t i = 0; i < n; i += 256) {
        size_t m = (n-i) < 256 ? (n-i) : 256;
        if (gOpts < 0) aprs_demodFeed(&dm, b+i, m); else d2_feed(&d2, b+i, m);
    }
}
static void initDemod(void)
{
    if (gOpts < 0) aprs_demodInit(&dm, cb, NULL); else d2_init(&d2, (uint32_t)gOpts, gSlices, cb2, NULL);
}
static int run(const chan_t *ch, int npk)
{
    static int16_t buf[200000];
    decoded = 0;
    initDemod();
    rng = 12345;
    for (int k = 0; k < npk; k++) {
        size_t n = genPacket(ch, buf, sizeof(buf)/2, k);
        feedAll(buf, n);
    }
    return decoded;
}

int main(int argc, char **argv)
{
    if (argc > 1 && strcmp(argv[1], "-o") == 0) {  /* -o opts slicers: matriz con demod2 */
        gOpts = atoi(argv[2]); gSlices = argc > 3 ? atoi(argv[3]) : 6;
        argc = 1;
    }
    if (argc > 1) {  /* archivo crudo s16le 8 kHz [opts slicers] */
        FILE *f = fopen(argv[1], "rb"); if (!f) { perror(argv[1]); return 1; }
        if (argc > 2) gOpts = atoi(argv[2]);
        if (argc > 3) gSlices = atoi(argv[3]);
        int16_t b[256]; size_t n; decoded = 0; verbose = getenv("SILENCIO") ? 0 : 1;
        initDemod();
        while ((n = fread(b, 2, 256, f)) > 0) feedAll(b, n);
        printf("decodificados=%d flags=%u crcErr=%u\n", decoded, dm.flagCount, dm.crcErrors);
        return 0;
    }
    const int N = argc > 2 ? atoi(argv[2]) : 60;
    (void)N;
    int NP = 60;
    chan_t base = { 30, 0, 0, 0, 8000, 0, 1, 0 };
    double tw[] = { -3, 0, 4, 7.5, 10 };
    printf("Paquetes decodificados de %d (ruido FM, SNR en banda 0..3.4 kHz)\n", NP);
    printf("SNR dB | twist -3   0  +4 +7.5 +10\n");
    for (int sdb = 18; sdb >= 0; sdb -= 2) {
        printf("%6d |      ", sdb);
        for (int t = 0; t < 5; t++) { chan_t c = base; c.snrDb = sdb; c.twistDb = tw[t]; printf("%3d ", run(&c, NP)); }
        printf("\n");
    }
    if (getenv("RELOJ")) {
        double ppm = atof(getenv("RELOJ"));
        printf("Con error de reloj %+.0f ppm:\n", ppm);
        for (int sdb = 12; sdb >= 4; sdb -= 2) {
            printf("%6d |      ", sdb);
            for (int t = 0; t < 5; t++) { chan_t c = base; c.snrDb = sdb; c.twistDb = tw[t]; c.baudPpm = ppm; c.toneOff = 0; printf("%3d ", run(&c, NP)); }
            printf("\n");
        }
    }
    printf("Error de reloj (SNR 10, twist +4): ");
    double pp[] = { -10000, -3000, 0, 3000, 10000 };
    for (int i = 0; i < 5; i++) { chan_t c = base; c.snrDb = 10; c.twistDb = 4; c.baudPpm = pp[i]; printf("%+.0f:%d ", pp[i], run(&c, NP)); }
    printf("\n");
    return 0;
}
