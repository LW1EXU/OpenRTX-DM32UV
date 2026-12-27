/*
 * SPDX-FileCopyrightText: Copyright 2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 *
 * Reflector command builder & favorites manager for D-Star and M17.
 * Supports linking, unlinking, info, echo, and automatic return to CQ / ALL
 * after transmitting a reflector control command.
 */
#ifndef REFLECTORS_H
#define REFLECTORS_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include "core/settings.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef enum {
    REFL_ACT_LINK = 0,
    REFL_ACT_UNLINK,
    REFL_ACT_INFO,
    REFL_ACT_ECHO,
    REFL_ACT_CQ,
    REFL_ACT_COUNT
} reflAction_t;

typedef enum {
    DSTAR_PFX_REF = 0,
    DSTAR_PFX_XRF,
    DSTAR_PFX_DCS,
    DSTAR_PFX_XLX,
    DSTAR_PFX_COUNT
} dstarPrefix_t;

typedef struct {
    const char *label;  /* Human label, e.g. "REF001 C" or "M17-ARG A" */
    const char *prefix; /* "REF", "XRF", "DCS", "XLX" or "M17-ARG" */
    uint16_t number;    /* D-Star reflector number (0..999) */
    char module;        /* 'A'..'Z' */
} reflPreset_t;

/* Format an exact 8-character D-Star URCALL command (space-padded, NUL-terminated):
 *   LINK   -> "REF001CL" / "XLX071AL"
 *   UNLINK -> "       U"
 *   INFO   -> "       I"
 *   ECHO   -> "       E"
 *   CQ     -> "CQCQCQ  " */
void refl_formatDstarUrcall(char out[9], dstarPrefix_t prefix, uint16_t number,
                            char module, reflAction_t action);

/* Format short human-readable D-Star reflector label (e.g. "REF001 C") */
void refl_formatDstarLabel(char out[9], dstarPrefix_t prefix, uint16_t number,
                           char module);

/* Format an M17 destination callsign command (up to 9 chars + NUL):
 *   LINK   -> "M17-ARG C" (or "M17-ARG L" depending on suffix; standard WPSD/mrefd:
 *              9-char reflector callsign + module, or "M17-XXX AL" / "U" / "I" / "E")
 *   UNLINK -> "U"
 *   INFO   -> "I"
 *   ECHO   -> "E"
 *   CQ     -> "" (broadcast ALL) */
void refl_formatM17Dest(char out[10], const char *code3, char module,
                        reflAction_t action);

/* Format short human-readable M17 reflector label (e.g. "M17-ARG C") */
void refl_formatM17Label(char out[10], const char *code3, char module);

/* Built-in preset lists */
size_t refl_getDstarPresetCount(void);
const reflPreset_t *refl_getDstarPreset(size_t idx);
size_t refl_getM17PresetCount(void);
const reflPreset_t *refl_getM17Preset(size_t idx);

const char *refl_getDstarPrefixName(dstarPrefix_t prefix);
const char *refl_getActionName(reflAction_t action);

/* Pending one-shot reflector command state (restores CQCQCQ / ALL after PTT) */
void refl_armDstarCommand(const char *urcall, const char *linkedLabel,
                          bool isUnlink);
void refl_armM17Command(const char *dest, const char *linkedLabel,
                        bool isUnlink);
bool refl_hasPendingCommand(void);
const char *refl_getPendingText(void);
/* Call periodically with current PTT state; returns true if settings changed */
bool refl_onPttTick(bool pttPressed, char dstarUrcall[9], char dstarLinked[9],
                    char m17Dest[10], char m17Linked[10]);

/* Clean D-Star routing fields just loaded from memory: stray editor cursors and
 * one-shot reflector commands that were never sent. */
void refl_sanitizeDstarSettings(settings_t *settings);

#ifdef __cplusplus
}
#endif

#endif /* REFLECTORS_H */
