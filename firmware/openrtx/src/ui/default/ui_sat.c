/*
 * SPDX-FileCopyrightText: Copyright 2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 *
 * OpenRTX-native Satellite Tracking UI for DM-32UV (240x320) & Linux emulator:
 *  - MENU_SAT_LIST:  Pass schedule sorted by urgency (LIVE first, then AOS)
 *  - MENU_SAT_TRACK: Live tracking screen with minimalist polar radar,
 *                    Az/El/Range/RIT, Doppler RX/TX, CTCSS, S-Meter, and
 *                    APRS satellite (ARISS) Last Heard / one-key beacon.
 *  - SETTINGS_SAT:   Location source (Auto GPS / Manual), Grid Maidenhead QTH,
 *                    Min Elevation filter, and TLE epoch info.
 */
#include <math.h>
#include <stdio.h>
#include <string.h>
#include "ui/ui_default.h"
#include "core/datetime.h"
#include "core/sat_store.h"
#include "core/sat_tracker.h"
#include "protocols/APRS/aprs.h"
#include "rtx/rtx.h"
#include "interfaces/platform.h"
#include "interfaces/delays.h"

#ifndef M_PI
#define M_PI 3.14159265358979323846
#endif

static const color_t sat_green = {  40, 220,  80, 255 };
static const color_t sat_red   = { 240,  55,  55, 255 };
static const color_t sat_cyan  = {  90, 200, 240, 255 };
static const color_t sat_dim   = { 120, 120, 125, 255 };
static const color_t sat_ring  = {  70,  75,  85, 255 };

static sat_list_item_t passList[SAT_MAX_COUNT];
static size_t passCount = 0u;
static bool passListValid = false;
static double passListJd = 0.0;
static uint32_t passListRev = 0u;
static double lastLookJd = 0.0;     /* Last update of the elevations in the list */

/* Restoring the built-in catalog erases what was loaded by cable: ask twice */
#define RESET_CONFIRM_MS 4000
static long long resetArmTick = 0;

bool ui_sat_isResetArmed(void)
{
    return (resetArmTick != 0) && ((getTick() - resetArmTick) < RESET_CONFIRM_MS);
}

static const char *obsLabel(sat_obs_src_t src)
{
    switch (src) {
        case SAT_OBS_GPS:      return "GPS";
        case SAT_OBS_LAST_GPS: return "Últ. GPS";
        default:               return "Manual";
    }
}

/* Orbits lose about a second per week in the best case, much more for low ones */
static color_t tleAgeColor(int16_t days)
{
    if (days < 0)   return color_grey;
    if (days <= 7)  return sat_green;
    if (days <= 14) return yellow_fab413;
    return sat_red;
}

/* Age of the oldest orbital data in the catalog */
static int16_t oldestTle(void)
{
    int16_t oldest = -1;
    for (size_t i = 0; i < sat_store_count(); ++i) {
        int16_t age = sat_tracker_tleAge(i, &last_state.time);
        if (age > oldest)
            oldest = age;
    }
    return oldest;
}

/* Locators of some cities, besides the GPS position and the one loaded by cable */
static const char *const gridPresets[] = {
    "GF05tj", /* Buenos Aires */
    "GF15ab", /* La Plata */
    "GF11fx", /* Mar del Plata */
    "FF97qb", /* Rosario */
    "FF78vn", /* Cordoba */
    "FF57nc", /* Mendoza */
    "FG73je", /* Tucuman */
    "FG75gf", /* Salta */
    "FF51xb", /* Neuquen */
    "FD55ue", /* Ushuaia */
    "GF15wc", /* Montevideo */
    "FF46pn", /* Santiago */
    "GG66qk", /* Sao Paulo */
    "FN20xr", /* New York */
    "IO91wm", /* London */
    "IN80dk", /* Madrid */
};
#define NUM_GRID_PRESETS (sizeof(gridPresets) / sizeof(gridPresets[0]))

/* 25-minute cache TTL: cold calculation runs on first entry, every 25 min
 * (refreshing GPS QTH + passes), on manual '*' refresh, or on TLE/QTH/RTC edits. */
#define SAT_CACHE_TTL_DAYS (1500.0 / 86400.0)

static void drawCalculatingBanner(void)
{
    gfx_clearScreen();
    _ui_drawTitle("Satélites");
    gfx_print((point_t){ 0, (int16_t)(CONFIG_SCREEN_HEIGHT / 2) },
              FONT_SIZE_8PT, TEXT_ALIGN_CENTER, sat_cyan, "Calculando pasadas...");
    gfx_render();
}

static void refreshListAt(const datetime_t *utc, const gps_t *gps, bool showBanner)
{
    if (showBanner)
        drawCalculatingBanner();
    sat_tracker_syncGpsNow(gps);
    passCount = sat_tracker_buildPassList(utc, gps, passList, SAT_MAX_COUNT);
    passListJd = sat_tracker_clockToJd(utc);
    passListRev = sat_store_revision();
    passListValid = true;
}

void ui_sat_refreshList(void)
{
    sat_tracker_syncGpsNow(&state.gps_data);
    passListValid = false;
}

size_t ui_sat_getListCount(void)
{
    if (!passListValid)
        refreshListAt(&state.time, &state.gps_data, true);
    return passCount;
}

bool ui_sat_getListEntry(size_t idx, uint8_t *satIdxOut)
{
    if (!passListValid)
        refreshListAt(&state.time, &state.gps_data, true);
    if (idx >= passCount)
        return false;
    if (satIdxOut != NULL)
        *satIdxOut = passList[idx].satIdx;
    return true;
}

bool ui_sat_getListPass(size_t idx, uint8_t *satIdxOut, const sat_pass_t **passOut)
{
    if (!passListValid)
        refreshListAt(&state.time, &state.gps_data, true);
    if (idx >= passCount)
        return false;
    if (satIdxOut != NULL)
        *satIdxOut = passList[idx].satIdx;
    if (passOut != NULL)
        *passOut = passList[idx].hasPass ? &passList[idx].pass : NULL;
    return true;
}

static void fmtCountdown(char *buf, size_t len, int32_t sec)
{
    if (sec < 0) sec = 0;
    int32_t h = sec / 3600;
    int32_t m = (sec % 3600) / 60;
    int32_t s = sec % 60;
    if (h > 0)
        sniprintf(buf, len, "%ldh%02ldm", (long)h, (long)m);
    else
        sniprintf(buf, len, "%02ld:%02ld", (long)m, (long)s);
}

static void fmtPowerShort(char *buf, size_t len, uint32_t mw)
{
    if (mw < 1000u)
        sniprintf(buf, len, "%umW", (unsigned)mw);
    else if ((mw % 1000u) == 0u)
        sniprintf(buf, len, "%uW", (unsigned)(mw / 1000u));
    else
        sniprintf(buf, len, "%u.%uW", (unsigned)(mw / 1000u), (unsigned)((mw % 1000u) / 100u));
}

static void fmtFreqMhz(char *buf, size_t len, uint32_t hz)
{
    uint32_t mhz = hz / 1000000u;
    uint32_t rem = (hz % 1000000u) / 10u; /* 10 Hz resolution */
    sniprintf(buf, len, "%lu.%05lu", (unsigned long)mhz, (unsigned long)rem);
}

/* --- Screen 1: MENU_SAT_LIST (Pass schedule + Settings entry) --- */
void _ui_drawMenuSatList(ui_state_t *ui_state)
{
    double nowJd = sat_tracker_clockToJd(&last_state.time);
    bool needFullRebuild = !passListValid
                        || (sat_store_revision() != passListRev)
                        || (nowJd < (passListJd - 60.0 / 86400.0))
                        || ((nowJd - passListJd) >= SAT_CACHE_TTL_DAYS);

    if (needFullRebuild) {
        refreshListAt(&last_state.time, &last_state.gps_data, true);
    } else {
        /* The elevation of the satellites passing now, once per second */
        bool updateLook = (nowJd < lastLookJd) || ((nowJd - lastLookJd) >= (0.9 / 86400.0));
        if (updateLook)
            lastLookJd = nowJd;

        /* Update countdowns in O(N) arithmetic (0 ms); only refresh a single sat if it finishes LOS */
        bool needResort = false;
        for (size_t i = 0; i < passCount; ++i) {
            if (!passList[i].hasPass)
                continue;
            int32_t dAos = (int32_t)floor((passList[i].aosJd - nowJd) * 86400.0 + 0.5);
            int32_t dLos = (int32_t)floor((passList[i].losJd - nowJd) * 86400.0 + 0.5);
            passList[i].secToAos = dAos;
            passList[i].secToLos = dLos;
            if (!passList[i].inProgress && dAos <= 0 && dLos > 0) {
                passList[i].inProgress = true;
                passList[i].pass.inProgress = true;
                needResort = true;
            } else if (passList[i].inProgress && dLos <= 0) {
                sat_tracker_refreshPassItem(&last_state.time, &last_state.gps_data, &passList[i]);
                needResort = true;
            }
            if (updateLook && passList[i].inProgress)
                sat_tracker_refreshLook(nowJd, &last_state.gps_data, &passList[i]);
        }
        if (needResort) {
            /* The cursor follows the satellite, not the row */
            size_t cur = ui_state->menu_selected;
            uint8_t curSat = (cur < passCount) ? passList[cur].satIdx : 0u;
            sat_tracker_sortPassList(passList, passCount);
            for (size_t i = 0; (cur < passCount) && (i < passCount); ++i) {
                if (passList[i].satIdx == curSat) {
                    ui_state->menu_selected = (uint8_t)i;
                    break;
                }
            }
        }
    }

    gfx_clearScreen();

    _ui_drawTitle("Satélites");

    /* Total rows: passCount satellites + 1 trailing "[Sat Settings]" item */
    size_t totalRows = passCount + 1u;
    size_t sel = ui_state->menu_selected;
    if (sel >= totalRows) sel = 0u;

    const int16_t rowH = (CONFIG_SCREEN_HEIGHT >= 300) ? 31 : 16;
    const int16_t topY = (CONFIG_SCREEN_HEIGHT >= 300) ? 36 : 28;
    size_t maxVis = (size_t)((CONFIG_SCREEN_HEIGHT - topY - 22) / rowH);
    if (maxVis < 3u) maxVis = 3u;
    size_t firstRow = (sel >= maxVis) ? (sel - maxVis + 1u) : 0u;

    for (size_t i = 0; i < maxVis && (firstRow + i) < totalRows; ++i) {
        size_t idx = firstRow + i;
        int16_t y = (int16_t)(topY + (int16_t)(i * (size_t)rowH));
        bool isSel = (idx == sel);

        if (isSel) {
            point_t rpos = { 6, y };
            gfx_drawRect(rpos, (uint16_t)(CONFIG_SCREEN_WIDTH - 12),
                         (uint16_t)(rowH - 1), yellow_fab413, true);
        }

        color_t fg = isSel ? color_black : color_white;
        int16_t textY = (int16_t)(y + rowH - 8);
        point_t lp = { 14, textY };
        point_t rp = { 14, textY };

        if (idx == passCount) {
            gfx_print(lp, FONT_SIZE_8PT, TEXT_ALIGN_LEFT,
                      isSel ? color_black : yellow_fab413, "Ajustes");
            continue;
        }

        const sat_list_item_t *it = &passList[idx];
        gfx_print(lp, FONT_SIZE_8PT, TEXT_ALIGN_LEFT, fg, "%s", it->name);

        char badge[24];
        color_t bCol = fg;
        if (it->inProgress) {
            char cd[12];
            fmtCountdown(cd, sizeof(cd), it->secToLos);
            sniprintf(badge, sizeof(badge), "YA %s %d°", cd, (int)it->curElDeg);
            bCol = isSel ? color_black : sat_green;
        } else if (it->hasPass) {
            char cd[12];
            fmtCountdown(cd, sizeof(cd), it->secToAos);
            sniprintf(badge, sizeof(badge), "%s %d°", cd, (int)it->maxElDeg);
            bCol = isSel ? color_black : sat_cyan;
        } else {
            sniprintf(badge, sizeof(badge), ">48h");
            bCol = isSel ? color_black : sat_dim;
        }
        gfx_print(rp, FONT_SIZE_6PT, TEXT_ALIGN_RIGHT, bCol, "%s", badge);
    }

    /* Footer hint: the passes need the time, and a location */
    int16_t age = oldestTle();
    if (age < 0)
        _ui_drawFooter("Falta poner la hora", KEY_ICON_BACK "volver");
    else if (age > 14)
        _ui_drawFooter("Órbitas viejas", obsLabel(sat_tracker_obsSource(&last_state.gps_data)));
    else
        _ui_drawFooter(KEY_ICON_MENU "seguir", obsLabel(sat_tracker_obsSource(&last_state.gps_data)));
#if CONFIG_SCREEN_HEIGHT < 300
    gfx_drawHLine((int16_t)(CONFIG_SCREEN_HEIGHT - 20), 1, color_grey);
    point_t fp = { (int16_t)(CONFIG_SCREEN_WIDTH / 2), (int16_t)(CONFIG_SCREEN_HEIGHT - 6) };
    gfx_print(fp, FONT_SIZE_6PT, TEXT_ALIGN_CENTER, sat_dim,
              "Menu: seguir  *: actualizar");
#endif
}

/* --- Polar radar projection helper --- */
static point_t polarToScreen(point_t center, int16_t radius, double azDeg, double elDeg)
{
    if (elDeg < 0.0) elDeg = 0.0;
    if (elDeg > 90.0) elDeg = 90.0;
    double r = (double)radius * (90.0 - elDeg) / 90.0;
    double rad = azDeg * M_PI / 180.0;
    point_t pt;
    pt.x = (int16_t)(center.x + (int16_t)(r * sin(rad) + (sin(rad) >= 0.0 ? 0.5 : -0.5)));
    pt.y = (int16_t)(center.y - (int16_t)(r * cos(rad) + (cos(rad) >= 0.0 ? 0.5 : -0.5)));
    return pt;
}

/* --- Screen 2: MENU_SAT_TRACK (Live radar + Az/El + Doppler + S-Meter) --- */
void _ui_drawMenuSatTrack(ui_state_t *ui_state)
{
    (void)ui_state;
    static sat_track_snap_t sn;
    sat_tracker_getSnapshot(&sn);

    gfx_clearScreen();

    /* 1) Top bar: Satellite name + Mode + AOS/LOS countdown */
    bool isTx = platform_getPttStatus();
    bool isAprs = (sn.flags & SAT_FLAG_APRS) != 0u;
    bool isRxOnly = ((sn.flags & SAT_FLAG_RX_ONLY) != 0u) || (sn.txHz == 0u);

    point_t tpL = { 6, 15 };
    gfx_print(tpL, FONT_SIZE_8PT, TEXT_ALIGN_LEFT,
              isTx ? sat_red : yellow_fab413, "%s %s",
              sn.name, isAprs ? "[APRS]" : (isRxOnly ? "[RX]" : "[FM]"));

    char cd[16] = "--:--";
    color_t cdCol = sat_dim;
    if (sn.pass.found) {
        if (sn.pass.inProgress) {
            char tbuf[10];
            fmtCountdown(tbuf, sizeof(tbuf), sn.secToLos);
            sniprintf(cd, sizeof(cd), "LOS %s", tbuf);
            cdCol = sat_green;
        } else {
            char tbuf[10];
            fmtCountdown(tbuf, sizeof(tbuf), sn.secToAos);
            sniprintf(cd, sizeof(cd), "AOS %s", tbuf);
            cdCol = sat_cyan;
        }
    }
    point_t tpR = { 6, 15 };
    gfx_print(tpR, FONT_SIZE_6PT, TEXT_ALIGN_RIGHT, cdCol, "%s", cd);
    gfx_drawHLine(22, 1, color_grey);

    /* 2) Middle-left: Minimalist OpenRTX polar sky radar */
    const int16_t radR = (CONFIG_SCREEN_HEIGHT >= 300) ? 46 : 24;
    const point_t ctr  = { (int16_t)(radR + 18), (int16_t)(28 + radR + 12) };

    gfx_drawCircle(ctr, (uint16_t)radR, sat_ring);
    gfx_drawCircle(ctr, (uint16_t)(radR / 2), sat_ring);
    point_t h0 = { (int16_t)(ctr.x - radR), ctr.y };
    point_t h1 = { (int16_t)(ctr.x + radR), ctr.y };
    point_t v0 = { ctr.x, (int16_t)(ctr.y - radR) };
    point_t v1 = { ctr.x, (int16_t)(ctr.y + radR) };
    gfx_drawLine(h0, h1, sat_ring);
    gfx_drawLine(v0, v1, sat_ring);

    /* Cardinal letters (TEXT_ALIGN_LEFT because TEXT_ALIGN_CENTER centers on full screen) */
    point_t pN = { (int16_t)(ctr.x - 3), (int16_t)(ctr.y - radR - 2) };
    point_t pS = { (int16_t)(ctr.x - 3), (int16_t)(ctr.y + radR + 10) };
    point_t pE = { (int16_t)(ctr.x + radR + 4), (int16_t)(ctr.y + 3) };
    point_t pW = { (int16_t)(ctr.x - radR - 11), (int16_t)(ctr.y + 3) };
    gfx_print(pN, FONT_SIZE_5PT, TEXT_ALIGN_LEFT, sat_dim, "N");
    gfx_print(pS, FONT_SIZE_5PT, TEXT_ALIGN_LEFT, sat_dim, "S");
    gfx_print(pE, FONT_SIZE_5PT, TEXT_ALIGN_LEFT, sat_dim, "E");
    gfx_print(pW, FONT_SIZE_5PT, TEXT_ALIGN_LEFT, sat_dim, "W");

    /* Predicted pass trajectory arc (AOS -> TCA -> LOS) */
    if (sn.pass.found && sn.pass.arcCount >= 2u) {
        for (uint8_t i = 0; i + 1u < sn.pass.arcCount; ++i) {
            point_t a = polarToScreen(ctr, radR, sn.pass.arc[i].azDeg, sn.pass.arc[i].elDeg);
            point_t b = polarToScreen(ctr, radR, sn.pass.arc[i + 1u].azDeg, sn.pass.arc[i + 1u].elDeg);
            gfx_drawLine(a, b, sat_cyan);
        }
    }

    /* Live satellite dot when above horizon (or rim indicator if below) */
    if (sn.look.valid) {
        bool above = (sn.look.elDeg >= 0.0);
        point_t dot = polarToScreen(ctr, radR, sn.look.azDeg, above ? sn.look.elDeg : 0.0);
        point_t box = { (int16_t)(dot.x - 3), (int16_t)(dot.y - 3) };
        gfx_drawRect(box, 7, 7, above ? sat_green : yellow_fab413, above);
    }

    /* 3) Middle-right: Clean numeric look angles & telemetry */
    int16_t rxCol = (int16_t)(ctr.x + radR + 18);
    int16_t ry = 44;
    int azI  = sn.look.valid ? (int)(sn.look.azDeg + 0.5) : 0;
    int elI  = sn.look.valid ? (int)(sn.look.elDeg + (sn.look.elDeg >= 0.0 ? 0.5 : -0.5)) : 0;
    int rngI = sn.look.valid ? (int)(sn.look.rangeKm + 0.5) : 0;
    if (rngI < 0) rngI = 0;
    if (rngI > 99999) rngI = 99999;
    int maxI = sn.pass.found ? (int)(sn.pass.maxElDeg + 0.5) : 0;

    gfx_print((point_t){ rxCol, ry }, FONT_SIZE_8PT, TEXT_ALIGN_LEFT, color_white,
              "AZ  %3d°", azI);
    ry += 20;
    gfx_print((point_t){ rxCol, ry }, FONT_SIZE_8PT, TEXT_ALIGN_LEFT,
              (elI >= 0) ? sat_green : sat_dim, "EL %+3d°", elI);
    ry += 20;
    gfx_print((point_t){ rxCol, ry }, FONT_SIZE_6PT, TEXT_ALIGN_LEFT, color_white,
              "Dist %d km", rngI);
    ry += 17;
    gfx_print((point_t){ rxCol, ry }, FONT_SIZE_6PT, TEXT_ALIGN_LEFT, sat_cyan,
              "Máx %2d° %s", maxI, obsLabel(sn.obsSrc));
    ry += 17;
    gfx_print((point_t){ rxCol, ry }, FONT_SIZE_6PT, TEXT_ALIGN_LEFT,
              (sn.ritHz != 0) ? yellow_fab413 : sat_dim,
              "RIT %+ld Hz", (long)sn.ritHz);

    /* 4) Lower block: Live Doppler RX & TX frequencies + CTCSS + Power */
    int16_t fY = (CONFIG_SCREEN_HEIGHT >= 300) ? 156 : 90;
    gfx_drawHLine((int16_t)(fY - 6), 1, color_grey);

    char fRx[16], fTx[16], pwr[16];
    fmtFreqMhz(fRx, sizeof(fRx), sn.rxHz);
    fmtPowerShort(pwr, sizeof(pwr), last_state.channel.power);

    gfx_print((point_t){ 8, (int16_t)(fY + 14) }, FONT_SIZE_10PT, TEXT_ALIGN_LEFT,
              isTx ? sat_dim : color_white, "RX %s", fRx);

    if (!isRxOnly && sn.txHz > 0u) {
        fmtFreqMhz(fTx, sizeof(fTx), sn.txHz);
        gfx_print((point_t){ 8, (int16_t)(fY + 38) }, FONT_SIZE_10PT, TEXT_ALIGN_LEFT,
                  isTx ? sat_red : yellow_fab413, "TX %s", fTx);
    } else {
        gfx_print((point_t){ 8, (int16_t)(fY + 38) }, FONT_SIZE_8PT, TEXT_ALIGN_LEFT,
                  sat_dim, "Solo recepción");
    }

    /* Subtone + Power + Status line */
    int16_t infoY = (int16_t)(fY + 60);
    if (sn.txCtcssX10 > 0u) {
        gfx_print((point_t){ 8, infoY }, FONT_SIZE_6PT, TEXT_ALIGN_LEFT, color_white,
                  sn.arming ? "Tono %u.%u  Activar: 2 s de PTT" : "Tono %u.%u  %s  SQL %u",
                  (unsigned)(sn.txCtcssX10 / 10u), (unsigned)(sn.txCtcssX10 % 10u),
                  pwr, (unsigned)last_state.settings.sqlLevel);
    } else {
        gfx_print((point_t){ 8, infoY }, FONT_SIZE_6PT, TEXT_ALIGN_LEFT, color_white,
                  "Sin tono  %s  SQL %u", pwr, (unsigned)last_state.settings.sqlLevel);
    }

    /* Pass window (local clock AOS-LOS + duration) */
    int16_t extraY = (int16_t)(infoY + 19);
    if (sn.tleAgeDays < 0 && CONFIG_SCREEN_HEIGHT >= 300) {
        gfx_print((point_t){ 8, extraY }, FONT_SIZE_6PT, TEXT_ALIGN_LEFT, sat_red,
                  "Falta la hora: GPS o Ajustes");
        extraY += 18;
    } else if (sn.pass.found && CONFIG_SCREEN_HEIGHT >= 300) {
        datetime_t aosUtc, losUtc;
        sat_jd_to_datetime(sn.pass.aosJd, &aosUtc);
        sat_jd_to_datetime(sn.pass.losJd, &losUtc);
        datetime_t aosLoc = utcToLocalTime(aosUtc, last_state.settings.utc_timezone);
        datetime_t losLoc = utcToLocalTime(losUtc, last_state.settings.utc_timezone);
        int durM = (int)(((sn.pass.losJd - sn.pass.aosJd) * 1440.0) + 0.5);
        if (durM < 1) durM = 1;
        gfx_print((point_t){ 8, extraY }, FONT_SIZE_6PT, TEXT_ALIGN_LEFT, sat_cyan,
                  "Pasa %02d:%02d-%02d:%02d (%d min)",
                  aosLoc.hour, aosLoc.minute, losLoc.hour, losLoc.minute, durM);
        extraY += 18;
    }

    /* APRS Satellite live banner (when tracking ISS APRS etc.) */
    if (isAprs && CONFIG_SCREEN_HEIGHT >= 300) {
        aprsRxEntry_t latest;
        if (aprs_rxLogGet(0u, &latest)) {
            gfx_print((point_t){ 8, extraY }, FONT_SIZE_6PT, TEXT_ALIGN_LEFT, sat_green,
                      "ARISS: %s", latest.src);
        } else {
            gfx_print((point_t){ 8, extraY }, FONT_SIZE_6PT, TEXT_ALIGN_LEFT, sat_cyan,
                      "Menú: enviar baliza");
        }
        extraY += 18;
    }
    if (sn.tleAgeDays >= 0 && CONFIG_SCREEN_HEIGHT >= 300) {
        gfx_print((point_t){ 8, extraY }, FONT_SIZE_6PT, TEXT_ALIGN_LEFT,
                  tleAgeColor(sn.tleAgeDays), "Órbita de hace %d días%s", (int)sn.tleAgeDays,
                  sn.canArm ? "   *: activar" : "");
    }

    /* 5) Live S-Meter bar at bottom (essential for hand-pointing Yagi/whip) */
    int16_t smY = (int16_t)(CONFIG_SCREEN_HEIGHT - 44);
    int16_t barW = (int16_t)(CONFIG_SCREEN_WIDTH - 16);
    int16_t barH = 12;
    gfx_drawRect((point_t){ 8, smY }, (uint16_t)barW, (uint16_t)barH, sat_ring, false);

    /* Map RSSI -127..-60 dBm -> 0..barW-2 */
    int rssiVal = (int)last_state.rssi;
    if (rssiVal < -127) rssiVal = -127;
    if (rssiVal > -60)  rssiVal = -60;
    int16_t fillW = (int16_t)(((rssiVal + 127) * (barW - 2)) / 67);
    if (fillW > 0) {
        color_t sCol = (rssiVal > -85) ? sat_green : yellow_fab413;
        gfx_drawRect((point_t){ 9, (int16_t)(smY + 1) },
                     (uint16_t)fillW, (uint16_t)(barH - 2), sCol, true);
    }
    gfx_print((point_t){ 8, (int16_t)(smY + 24) }, FONT_SIZE_5PT, TEXT_ALIGN_LEFT,
              sat_dim, "%d dBm  Perilla: RIT  #: potencia", rssiVal);
}

/* --- Screen 3: SETTINGS_SAT (QTH Mode / Grid Preset / Min El / TLE Info) --- */
void _ui_drawSettingsSat(ui_state_t *ui_state)
{
    sat_qth_t qth;
    sat_store_getQth(&qth);

    gfx_clearScreen();
    _ui_drawTitle("Satélites");

    char gridBuf[7];
    aprs_latLonToMaidenhead(qth.manLatMicroDeg, qth.manLonMicroDeg, gridBuf);

    char vals[4][24];
    sniprintf(vals[0], sizeof(vals[0]), "%s", qth.locMode ? "Manual" : "GPS");
    sniprintf(vals[1], sizeof(vals[1]), "%s", gridBuf);
    sniprintf(vals[2], sizeof(vals[2]), "%u°", (unsigned)qth.minElDeg);
    int16_t age = oldestTle();
    if (ui_sat_isResetArmed())
        sniprintf(vals[3], sizeof(vals[3]), "¿De fábrica?");
    else if (age >= 0)
        sniprintf(vals[3], sizeof(vals[3]), "%u, hace %d d", (unsigned)sat_store_count(), (int)age);
    else
        sniprintf(vals[3], sizeof(vals[3]), "%u, %u.%03u",
                  (unsigned)sat_store_count(), (unsigned)qth.tleYear, (unsigned)qth.tleDay);

    static const char *const names[4] = {
        "Ubicación", "Locator", "Elevación mín.", "Órbitas"
    };

    const int16_t rowH = 31;
    const int16_t topY = 36;
    for (uint8_t i = 0; i < 4u; ++i) {
        int16_t y = (int16_t)(topY + i * rowH);
        bool sel = (ui_state->menu_selected == i);
        if (sel) {
            gfx_drawRect((point_t){ 6, y }, (uint16_t)(CONFIG_SCREEN_WIDTH - 12),
                         (uint16_t)(rowH - 1), yellow_fab413, true);
        }
        color_t fg = sel ? color_black : color_white;
        gfx_print((point_t){ 14, (int16_t)(y + 21) }, FONT_SIZE_8PT,
                  TEXT_ALIGN_LEFT, fg, "%s", names[i]);
        gfx_print((point_t){ 14, (int16_t)(y + 21) },
                  FONT_SIZE_8PT, TEXT_ALIGN_RIGHT,
                  sel ? color_black : yellow_fab413, "%s", vals[i]);
    }

    /* Show the position in use and where it comes from */
    sat_obs_t obs;
    sat_tracker_resolveObs(&last_state.gps_data, &obs, NULL);
    int32_t lat = (int32_t)floor(obs.latDeg * 1000000.0 + 0.5);
    int32_t lon = (int32_t)floor(obs.lonDeg * 1000000.0 + 0.5);
    int32_t aLat = lat < 0 ? -lat : lat;
    int32_t aLon = lon < 0 ? -lon : lon;
    gfx_print((point_t){ 0, (int16_t)(CONFIG_SCREEN_HEIGHT - 38) },
              FONT_SIZE_6PT, TEXT_ALIGN_CENTER, sat_cyan,
              "%s: %c%ld.%03ld %c%ld.%03ld",
              obsLabel(sat_tracker_obsSource(&last_state.gps_data)),
              (lat < 0) ? 'S' : 'N', (long)(aLat / 1000000), (long)((aLat % 1000000) / 1000),
              (lon < 0) ? 'O' : 'E', (long)(aLon / 1000000), (long)((aLon % 1000000) / 1000));
    _ui_drawFooter(ui_sat_isResetArmed() ? KEY_ICON_MENU "confirmar" : KEY_ICON_MENU "cambiar",
                   "*: guardar");
}

/* Next locator: cities, then the last GPS position and the one the user had */
static void nextLocator(sat_qth_t *qth)
{
    static int32_t userLat = 0, userLon = 0;
    static bool hasUser = false;

    char cur[7];
    aprs_latLonToMaidenhead(qth->manLatMicroDeg, qth->manLonMicroDeg, cur);

    size_t next = NUM_GRID_PRESETS;
    for (size_t i = 0; i < NUM_GRID_PRESETS; ++i) {
        if (strcmp(cur, gridPresets[i]) == 0)
            next = i + 1u;
    }

    bool isGps = qth->hasLastGps && (qth->manLatMicroDeg == qth->gpsLatMicroDeg)
              && (qth->manLonMicroDeg == qth->gpsLonMicroDeg);
    bool isPreset = (next != NUM_GRID_PRESETS)
                 || (strcmp(cur, gridPresets[NUM_GRID_PRESETS - 1u]) == 0);
    if (!isPreset && !isGps) {
        /* Not from this list: keep it so that it can be chosen again */
        userLat = qth->manLatMicroDeg;
        userLon = qth->manLonMicroDeg;
        hasUser = true;
        next = 0u;
    } else if (isGps) {
        next = hasUser ? (NUM_GRID_PRESETS + 1u) : 0u;
    } else if (next == NUM_GRID_PRESETS && !qth->hasLastGps) {
        next = hasUser ? (NUM_GRID_PRESETS + 1u) : 0u;
    }

    if (next < NUM_GRID_PRESETS) {
        sat_maidenhead_to_latlon(gridPresets[next],
                                 &qth->manLatMicroDeg, &qth->manLonMicroDeg);
    } else if (next == NUM_GRID_PRESETS) {
        qth->manLatMicroDeg = qth->gpsLatMicroDeg;
        qth->manLonMicroDeg = qth->gpsLonMicroDeg;
        qth->manAltM        = qth->gpsAltM;
    } else {
        qth->manLatMicroDeg = userLat;
        qth->manLonMicroDeg = userLon;
    }
}

void ui_sat_cycleSetting(uint8_t item)
{
    sat_qth_t qth;
    sat_store_getQth(&qth);

    if (item == 0u) {
        qth.locMode = qth.locMode ? 0u : 1u;
    } else if (item == 1u) {
        nextLocator(&qth);
    } else if (item == 2u) {
        static const uint8_t elSteps[4] = { 0u, 5u, 10u, 15u };
        uint8_t nxt = 5u;
        for (uint8_t i = 0; i < 4u; ++i) {
            if (qth.minElDeg == elSteps[i]) {
                nxt = elSteps[(i + 1u) % 4u];
                break;
            }
        }
        qth.minElDeg = nxt;
    } else if (item == 3u) {
        if (!ui_sat_isResetArmed()) {
            resetArmTick = getTick();
            return;
        }
        resetArmTick = 0;
        sat_store_loadDefaults();
        sat_store_getQth(&qth);
    }

    sat_store_setQth(&qth);
    passListValid = false;
}
