/*
 * SPDX-FileCopyrightText: Copyright 2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 *
 * Monitor del sistema para builds de diagnóstico (DM32UV_DIAG_AFCAP): CPU
 * libre, atraso de la vuelta de la UI, eventos perdidos y duración de la
 * vuelta de rtx, informado por UART0 cada 2 s como una línea de texto:
 *   "\nSYS t=<s> idle=<%> uiMax=<ms> uiLate=<n> uiRender=<ms> evDrop=<n>
 *    rtxMax=<ms> enc=<n> op=<modo/estado>\n"
 * En las builds normales todas las llamadas son vacías.
 */
#ifndef SYSDIAG_H
#define SYSDIAG_H

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#if defined(DM32UV_DIAG_AFCAP)
void sysdiag_start(void);                 /* hilo de medición de CPU libre */
void sysdiag_uiLoop(void);                /* comienzo de cada vuelta de la UI */
void sysdiag_uiRender(uint32_t ms);       /* duración de updateGUI + render */
void sysdiag_evDrop(void);                /* evento descartado por cola llena */
void sysdiag_rtxLoop(uint32_t us);        /* duración de una vuelta de rtx_task */
void sysdiag_note(uint8_t mode, uint8_t opStatus);
void sysdiag_report(void);                /* llamar seguido desde main_thread */
#else
static inline void sysdiag_start(void) {}
static inline void sysdiag_uiLoop(void) {}
static inline void sysdiag_uiRender(uint32_t ms) { (void)ms; }
static inline void sysdiag_evDrop(void) {}
static inline void sysdiag_rtxLoop(uint32_t us) { (void)us; }
static inline void sysdiag_note(uint8_t mode, uint8_t opStatus) { (void)mode; (void)opStatus; }
static inline void sysdiag_report(void) {}
#endif

#ifdef __cplusplus
}
#endif

#endif /* SYSDIAG_H */
