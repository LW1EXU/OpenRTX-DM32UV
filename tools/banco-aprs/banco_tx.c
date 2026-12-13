// SPDX-License-Identifier: GPL-3.0-or-later
/* Banco de APRS TX: modula con aprs_modulateBell202Ex del firmware (desviación
 * directa, 16384 = 2,4 kHz como el FM-RAM del handy), agrega ruido de FM
 * (triangular, nivel absoluto en unidades de desviación), aplica el receptor
 * (de-énfasis 750 us o plano) y decodifica con el demod del firmware. */
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdint.h>
#include "protocols/APRS/aprs.h"

static uint64_t rng = 88172645463325252ULL;
static double urand(void){ rng = rng*6364136223846793005UL+1442695040888963407UL; return ((rng>>11)&((1UL<<53)-1))/(double)(1UL<<53); }
static double grand(void){ double u=urand()+1e-12,v=urand(); return sqrt(-2*log(u))*cos(2*M_PI*v); }

static int16_t pcm[200000]; static size_t npcm;
static void sink(const int16_t *s, size_t n, void *c){ (void)c; for (size_t i=0;i<n && npcm<200000;i++) pcm[npcm++]=s[i]; }
static int decoded;
static void cb(const aprsPacket_t *p, void *c){ (void)p; (void)c; decoded++; }

/* devuelve paquetes decodificados de np */
static int run(int markPk, int spacePk, double noiseRms, int deemph, int np)
{
    static aprsDemod_t dm;
    aprs_demodInit(&dm, cb, NULL);
    decoded = 0;
    for (int k = 0; k < np; k++) {
        char info[96]; snprintf(info, sizeof info, "!3436.12S/05822.45W>Banco TX %04d OpenRTX DM32UV", k);
        uint8_t frame[APRS_MAX_FRAME_LEN];
        size_t fl = aprs_buildAx25Ui(frame, sizeof frame, "LW1EXU", 7, "APORTX", 0, "WIDE1", 1, info);
        npcm = 0;
        for (int i = 0; i < 400; i++) { int16_t z = 0; sink(&z, 1, NULL); }
        aprs_modulateBell202Ex(frame, fl, 20, 4, (int16_t)markPk, (int16_t)spacePk, sink, NULL);
        for (int i = 0; i < 800; i++) { int16_t z = 0; sink(&z, 1, NULL); }
        /* discriminador: señal (en Hz de desviación) + ruido FM triangular */
        double a = exp(-1.0/(8000.0*750e-6)), y = 0, prevn = 0;
        static int16_t out[200000];
        for (size_t i = 0; i < npcm; i++) {
            double dev = pcm[i] * (2400.0/16384.0);
            double n = grand() * noiseRms; double nf = n - prevn; prevn = n;
            double x = dev + nf;
            if (deemph) { y = a*y + (1-a)*x; x = y * 3.2; }
            double v = x * 3.0;   /* ~4000 cuentas por kHz como el handy */
            if (v > 32767) v = 32767; if (v < -32768) v = -32768;
            out[i] = (int16_t)lrint(v);
        }
        aprs_demodFeed(&dm, out, npcm);
    }
    return decoded;
}

int main(void)
{
    struct { const char *nom; int m, s; } var[] = {
        { "DDS-like 3.0k/3.0k ", 20480, 20480 },
        { "plano 2.4k/2.4k    ", 16384, 16384 },
        { "pre-enf 1.65k/3.0k ", 11264, 20480 },
        { "medio   2.1k/3.0k  ", 14336, 20480 },
        { "pre-enf 1.8k/3.3k  ", 12288, 22528 },
        { "plano 3.5k/3.5k    ", 23893, 23893 },
        { "plano 1.5k/1.5k    ", 10240, 10240 },
        { "+3dB  3.0k/4.2k    ", 20480, 28672 },
    };
    const int NP = 60;
    for (int de = 1; de >= 0; de--) {
        printf("\nReceptor %s — paquetes OK de %d por ruido FM (rms Hz)\n", de ? "CON de-énfasis (radio común)" : "PLANO (discriminador/SDR)", NP);
        printf("variante             ");
        double nl[] = { 500, 600, 700, 800, 900, 1000 };
        for (int j = 0; j < 6; j++) printf("%6.0f", nl[j]);
        printf("\n");
        for (int v = 0; v < 8; v++) {
            printf("%s  ", var[v].nom);
            for (int j = 0; j < 6; j++) printf("%6d", run(var[v].m, var[v].s, nl[j], de, NP));
            printf("\n");
        }
    }
    return 0;
}
