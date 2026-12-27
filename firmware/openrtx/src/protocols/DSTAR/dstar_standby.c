/*
 * SPDX-FileCopyrightText: Copyright 2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */
#include "dstar_standby.h"
#include <stddef.h>
#include <string.h>

static size_t trimmedLen(const char *s)
{
    size_t n = strlen(s);
    while (n > 0u && s[n - 1u] == ' ')
        n--;
    return n;
}

static bool sameCall(const char *a, const char *b)
{
    if (a == NULL || b == NULL)
        return false;
    size_t n = trimmedLen(a);
    return (n > 0u) && (n == trimmedLen(b)) && (memcmp(a, b, n) == 0);
}

void dstar_standby_rxStart(dstar_standby_t *st, long long nowMs,
                           const char *ur, const char *myCall)
{
    st->active = true;
    st->recent = st->hasLast
              && ((nowMs - st->lastMs) <= DSTAR_STANDBY_RECENT_MS);
    st->toMe = sameCall(ur, myCall);
}

void dstar_standby_rxHeader(dstar_standby_t *st, const char *ur,
                            const char *myCall)
{
    st->toMe = sameCall(ur, myCall);
}

dstar_beep_t dstar_standby_rxEnd(dstar_standby_t *st, long long nowMs,
                                 dstar_standby_mode_t mode)
{
    if (!st->active)
        return DSTAR_BEEP_NONE;

    st->active = false;
    st->lastMs = nowMs;
    st->hasLast = true;

    if (mode == DSTAR_STANDBY_OFF)
        return DSTAR_BEEP_NONE;
    if (!st->toMe || (mode == DSTAR_STANDBY_ON))
        return DSTAR_BEEP_NORMAL;
    if ((mode == DSTAR_STANDBY_ALARM) && !st->recent)
        return DSTAR_BEEP_ALARM;
    return DSTAR_BEEP_HIGH;
}

void dstar_standby_rxCancel(dstar_standby_t *st)
{
    st->active = false;
}

void dstar_standby_txEnd(dstar_standby_t *st, long long nowMs)
{
    st->lastMs = nowMs;
    st->hasLast = true;
}
