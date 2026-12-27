/*
 * SPDX-FileCopyrightText: Copyright 2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 *
 * Reflector command builder & favorites manager for D-Star and M17.
 */
#include "core/reflectors.h"
#include <stdio.h>
#include <string.h>

static const char *const dstarPrefixNames[DSTAR_PFX_COUNT] = {
    "REF", "XRF", "DCS", "XLX"
};

static const char *const actionNames[REFL_ACT_COUNT] = {
    "Link", "Unlink", "Info", "Echo", "CQ/ALL"
};

static const reflPreset_t dstarPresets[] = {
    { "REF001 C", "REF", 1u,   'C' },
    { "REF030 C", "REF", 30u,  'C' },
    { "XLX071 A", "XLX", 71u,  'A' },
    { "XRF071 A", "XRF", 71u,  'A' },
    { "DCS006 B", "DCS", 6u,   'B' },
    { "XLX307 D", "XLX", 307u, 'D' },
    { "REF014 C", "REF", 14u,  'C' },
    { "XLX017 A", "XLX", 17u,  'A' },
};

static const reflPreset_t m17Presets[] = {
    { "M17-ARG A", "ARG", 0u, 'A' },
    { "M17-ARG C", "ARG", 0u, 'C' },
    { "M17-M17 C", "M17", 0u, 'C' },
    { "M17-USA A", "USA", 0u, 'A' },
    { "M17-EUR A", "EUR", 0u, 'A' },
    { "M17-BRA A", "BRA", 0u, 'A' },
    { "M17-ESP A", "ESP", 0u, 'A' },
    { "M17-LAT A", "LAT", 0u, 'A' },
};

typedef struct {
    bool active;
    bool sawPtt;
    bool isDstar;
    bool isUnlink;
    uint8_t releaseTicks;
    char cmd[10];
    char label[10];
} pendingCmd_t;

static pendingCmd_t pendingCmd = { 0 };

static char sanitizeModule(char m)
{
    if (m >= 'a' && m <= 'z')
        m = (char)(m - 'a' + 'A');
    if (m < 'A' || m > 'Z')
        m = 'A';
    return m;
}

const char *refl_getDstarPrefixName(dstarPrefix_t prefix)
{
    if ((unsigned)prefix >= DSTAR_PFX_COUNT)
        return "REF";
    return dstarPrefixNames[prefix];
}

const char *refl_getActionName(reflAction_t action)
{
    if ((unsigned)action >= REFL_ACT_COUNT)
        return "Link";
    return actionNames[action];
}

void refl_formatDstarUrcall(char out[9], dstarPrefix_t prefix, uint16_t number,
                            char module, reflAction_t action)
{
    if (out == NULL)
        return;

    switch (action) {
        case REFL_ACT_UNLINK:
            memcpy(out, "       U", 9);
            return;
        case REFL_ACT_INFO:
            memcpy(out, "       I", 9);
            return;
        case REFL_ACT_ECHO:
            memcpy(out, "       E", 9);
            return;
        case REFL_ACT_CQ:
            memcpy(out, "CQCQCQ  ", 9);
            return;
        case REFL_ACT_LINK:
        default: {
            uint16_t n = number % 1000u;
            char mod = sanitizeModule(module);
            snprintf(out, 9, "%s%03u%cL", refl_getDstarPrefixName(prefix),
                     (unsigned)n, mod);
            return;
        }
    }
}

void refl_formatDstarLabel(char out[9], dstarPrefix_t prefix, uint16_t number,
                           char module)
{
    if (out == NULL)
        return;
    uint16_t n = number % 1000u;
    char mod = sanitizeModule(module);
    snprintf(out, 9, "%s%03u %c", refl_getDstarPrefixName(prefix),
             (unsigned)n, mod);
}

void refl_formatM17Dest(char out[10], const char *code3, char module,
                        reflAction_t action)
{
    if (out == NULL)
        return;

    switch (action) {
        case REFL_ACT_UNLINK:
            strcpy(out, "UNLINK");
            return;
        case REFL_ACT_INFO:
            strcpy(out, "INFO");
            return;
        case REFL_ACT_ECHO:
            strcpy(out, "ECHO");
            return;
        case REFL_ACT_CQ:
            out[0] = '\0';
            return;
        case REFL_ACT_LINK:
        default: {
            char c[4] = { 'M', '1', '7', '\0' };
            if (code3 != NULL && code3[0] != '\0') {
                size_t i = 0;
                for (; i < 3u && code3[i] != '\0'; ++i) {
                    char ch = code3[i];
                    if (ch >= 'a' && ch <= 'z')
                        ch = (char)(ch - 'a' + 'A');
                    c[i] = ch;
                }
                c[i] = '\0';
            }
            char mod = sanitizeModule(module);
            /* Standard M17 / WPSD / mrefd reflector link destination:
             * "M17-XXX M" (9 chars max in base-40 M17 callsign) */
            snprintf(out, 10, "M17-%s %c", c, mod);
            return;
        }
    }
}

void refl_formatM17Label(char out[10], const char *code3, char module)
{
    refl_formatM17Dest(out, code3, module, REFL_ACT_LINK);
}

size_t refl_getDstarPresetCount(void)
{
    return sizeof(dstarPresets) / sizeof(dstarPresets[0]);
}

const reflPreset_t *refl_getDstarPreset(size_t idx)
{
    if (idx >= refl_getDstarPresetCount())
        return NULL;
    return &dstarPresets[idx];
}

size_t refl_getM17PresetCount(void)
{
    return sizeof(m17Presets) / sizeof(m17Presets[0]);
}

const reflPreset_t *refl_getM17Preset(size_t idx)
{
    if (idx >= refl_getM17PresetCount())
        return NULL;
    return &m17Presets[idx];
}

void refl_armDstarCommand(const char *urcall, const char *linkedLabel,
                          bool isUnlink)
{
    pendingCmd.active = true;
    pendingCmd.sawPtt = false;
    pendingCmd.isDstar = true;
    pendingCmd.isUnlink = isUnlink;
    pendingCmd.releaseTicks = 0u;
    strncpy(pendingCmd.cmd, urcall ? urcall : "CQCQCQ  ", sizeof(pendingCmd.cmd) - 1);
    pendingCmd.cmd[sizeof(pendingCmd.cmd) - 1] = '\0';
    strncpy(pendingCmd.label, linkedLabel ? linkedLabel : "",
            sizeof(pendingCmd.label) - 1);
    pendingCmd.label[sizeof(pendingCmd.label) - 1] = '\0';
}

void refl_armM17Command(const char *dest, const char *linkedLabel,
                        bool isUnlink)
{
    pendingCmd.active = true;
    pendingCmd.sawPtt = false;
    pendingCmd.isDstar = false;
    pendingCmd.isUnlink = isUnlink;
    pendingCmd.releaseTicks = 0u;
    strncpy(pendingCmd.cmd, dest ? dest : "", sizeof(pendingCmd.cmd) - 1);
    pendingCmd.cmd[sizeof(pendingCmd.cmd) - 1] = '\0';
    strncpy(pendingCmd.label, linkedLabel ? linkedLabel : "",
            sizeof(pendingCmd.label) - 1);
    pendingCmd.label[sizeof(pendingCmd.label) - 1] = '\0';
}

bool refl_hasPendingCommand(void)
{
    return pendingCmd.active;
}

const char *refl_getPendingText(void)
{
    return pendingCmd.active ? pendingCmd.cmd : "";
}

bool refl_onPttTick(bool pttPressed, char dstarUrcall[9], char dstarLinked[9],
                    char m17Dest[10], char m17Linked[10])
{
    if (!pendingCmd.active)
        return false;

    if (pttPressed) {
        pendingCmd.sawPtt = true;
        pendingCmd.releaseTicks = 0u;
        return false;
    }

    if (!pendingCmd.sawPtt)
        return false;

    /* Wait ~250 ms (10 UI ticks @ 40 Hz) after PTT release so OpMode_DSTAR /
     * OpMode_M17 finishes flushing the EOT frame before destination resets. */
    if (++pendingCmd.releaseTicks < 10u)
        return false;

    /* PTT was pressed and released: command transmitted!
     * Restore normal voice destination and update linked reflector label. */
    pendingCmd.active = false;
    pendingCmd.sawPtt = false;
    pendingCmd.releaseTicks = 0u;

    if (pendingCmd.isDstar) {
        if (dstarUrcall != NULL)
            strcpy(dstarUrcall, "CQCQCQ  ");
        if (dstarLinked != NULL) {
            if (pendingCmd.isUnlink)
                dstarLinked[0] = '\0';
            else if (pendingCmd.label[0] != '\0') {
                strncpy(dstarLinked, pendingCmd.label, 8);
                dstarLinked[8] = '\0';
            }
        }
    } else {
        if (m17Dest != NULL)
            m17Dest[0] = '\0'; /* Return to broadcast ALL after link/unlink */
        if (m17Linked != NULL) {
            if (pendingCmd.isUnlink)
                m17Linked[0] = '\0';
            else if (pendingCmd.label[0] != '\0') {
                strncpy(m17Linked, pendingCmd.label, 9);
                m17Linked[9] = '\0';
            }
        }
    }
    return true;
}

void refl_sanitizeDstarSettings(settings_t *settings)
{
    if (settings == NULL)
        return;

    /* Older versions stored the editor cursor when a field was confirmed empty */
    if (settings->dstar_urcall[0] == '_')
        settings->dstar_urcall[0] = '\0';
    if (settings->dstar_rpt1[0] == '_')
        settings->dstar_rpt1[0] = '\0';
    if (settings->dstar_rpt2[0] == '_')
        settings->dstar_rpt2[0] = '\0';
    if (settings->dstar_suffix[0] == '_')
        settings->dstar_suffix[0] = '\0';

    /* A reflector command is meant for one transmission, but the armed state
     * lives in RAM: if the radio was turned off before sending it, it would
     * otherwise go out in every transmission from then on. */
    const char *ur = settings->dstar_urcall;
    if (strnlen(ur, 8) < 8u)
        return;

    bool isLink = false;
    for (unsigned i = 0; i < DSTAR_PFX_COUNT; ++i) {
        if (strncmp(ur, dstarPrefixNames[i], 3) == 0 && ur[7] == 'L')
            isLink = true;
    }
    if (isLink || strncmp(ur, "       ", 7) == 0)
        settings->dstar_urcall[0] = '\0';
}
