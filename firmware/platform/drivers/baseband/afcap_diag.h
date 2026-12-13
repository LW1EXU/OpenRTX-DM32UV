/*
 * SPDX-License-Identifier: GPL-3.0-or-later
 *
 * Captura de diagnóstico del audio crudo de 8 kHz del discriminador (HR_C7000
 * MODEM_FM_RX_AUDIO) con volcado por la consola UART0. Solo activa en builds
 * con DM32UV_DIAG_AFCAP; en las normales todas las llamadas son vacías.
 *
 * Formato del volcado (little-endian):
 *   "\nAFCAP2" u8 modo ('A' APRS, 'M' M17, 'D' D-Star), u32 n, u32 msMedidos,
 *   u32 muestrasMedidas, u32 drops, u32 c1, u32 c2, u32 c3, int16 x n, "FIN\n"
 */
#ifndef AFCAP_DIAG_H
#define AFCAP_DIAG_H

#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#if defined(DM32UV_DIAG_AFCAP)
/* Guarda muestras en el buffer circular (~2 s). */
void afcap_push(const int16_t *pcm, size_t n);
/* Pide un volcado dentro de postMs (si no hubo otro en los últimos 3 s). */
void afcap_arm(char mode, uint32_t postMs);
/* Contadores que viajan en el encabezado del volcado. */
void afcap_setCounters(uint32_t c1, uint32_t c2, uint32_t c3);
/* Llamar seguido desde el hilo que lee: vuelca si venció el plazo. */
void afcap_service(void);
/* Al terminar un TX FM-RAM: línea de texto "\nTXSTAT <modo> sym=.. relleno=.. vaciados=..\n". */
void afcap_txReport(char mode);
#else
static inline void afcap_txReport(char mode) { (void)mode; }
static inline void afcap_push(const int16_t *pcm, size_t n) { (void)pcm; (void)n; }
static inline void afcap_arm(char mode, uint32_t postMs) { (void)mode; (void)postMs; }
static inline void afcap_setCounters(uint32_t c1, uint32_t c2, uint32_t c3) { (void)c1; (void)c2; (void)c3; }
static inline void afcap_service(void) {}
#endif

#ifdef __cplusplus
}
#endif

#endif
