/*
 * SPDX-FileCopyrightText: Copyright 2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 *
 * D-STAR standby beep: which tone to play when a received signal ends.
 * Follows the "Standby Beep" item of the Icom IC-705 and ID-4100 manuals.
 */
#ifndef DSTAR_STANDBY_H
#define DSTAR_STANDBY_H

#include <stdbool.h>

#ifdef __cplusplus
extern "C" {
#endif

/* A signal this soon after the last activity belongs to the same contact */
#define DSTAR_STANDBY_RECENT_MS 5000

/* Values of settings_t.dstar_standby. The settings of older versions hold 0
 * there, so 0 is the default (also the IC-705's). */
typedef enum {
    DSTAR_STANDBY_ALARM = 0, /* to me: alarm, or high tone during a contact */
    DSTAR_STANDBY_HIGH,      /* to me: high tone */
    DSTAR_STANDBY_ON,        /* same tone for every signal */
    DSTAR_STANDBY_OFF,
} dstar_standby_mode_t;

typedef enum {
    DSTAR_BEEP_NONE = 0,
    DSTAR_BEEP_NORMAL,
    DSTAR_BEEP_HIGH,
    DSTAR_BEEP_ALARM,
} dstar_beep_t;

typedef struct {
    long long lastMs; /* end of the last transmission or reception */
    bool hasLast;
    bool active;      /* receiving a signal */
    bool recent;      /* it started within DSTAR_STANDBY_RECENT_MS of lastMs */
    bool toMe;        /* its URCALL is my callsign */
} dstar_standby_t;

/* Signal start. ur is NULL until a header arrives (late entry). */
void dstar_standby_rxStart(dstar_standby_t *st, long long nowMs,
                           const char *ur, const char *myCall);
void dstar_standby_rxHeader(dstar_standby_t *st, const char *ur,
                            const char *myCall);
/* Signal end. Returns the tone to play, once per rxStart. */
dstar_beep_t dstar_standby_rxEnd(dstar_standby_t *st, long long nowMs,
                                 dstar_standby_mode_t mode);
/* Reception cut by the user: no tone. */
void dstar_standby_rxCancel(dstar_standby_t *st);
void dstar_standby_txEnd(dstar_standby_t *st, long long nowMs);

#ifdef __cplusplus
}
#endif

#endif /* DSTAR_STANDBY_H */
