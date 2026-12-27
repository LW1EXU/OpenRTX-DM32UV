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

/* Curated Maidenhead presets + custom editing via USB or Up/Down */
static const char *const gridPresets[] = {
    "GF05tj", /* Buenos Aires */
    "FF78wn", /* Cordoba */
    "FF57ob", /* Mendoza */
    "FF99pr", /* Rosario */
    "GF15wc", /* Montevideo */
    "FF46rq", /* Santiago */
    "GG66pj", /* Sao Paulo */
    "FN31pr", /* New York */
    "IO91wm", /* London */
    "IN80dj", /* Madrid */
};
#define NUM_GRID_PRESETS (sizeof(gridPresets) / sizeof(gridPresets[0]))

/* 25-minute cache TTL: cold calculation runs on first entry, every 25 min
 * (refreshing GPS QTH + passes), on manual '*' refresh, or on TLE/QTH/RTC edits. */
#define SAT_CACHE_TTL_DAYS (1500.0 / 86400.0)

static void drawCalculatingBanner(void)
{
    gfx_clearScreen();
    gfx_print((point_t){ 4, 14 }, FONT_SIZE_8PT, TEXT_ALIGN_LEFT,
              yellow_fab413, "SATELLITES");
    gfx_drawHLine(24, 1, color_grey);
    gfx_print((point_t){ 0, (int16_t)(CONFIG_SCREEN_HEIGHT / 2) },
              FONT_SIZE_8PT, TEXT_ALIGN_CENTER, sat_cyan, "Calculating passes...");
    gfx_render();
}

static void refreshListAt(const datetime_t *utc, const gps_t *gps, bool showBanner)
{
    if (showBanner)
        drawCalculatingBanner();
    sat_tracker_syncGpsNow(gps);
    passCount = sat_tracker_buildPassList(utc, gps, passList, SAT_MAX_COUNT);
    passListJd = sat_datetime_to_jd(utc);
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
    double nowJd = sat_datetime_to_jd(&last_state.time);
    bool needFullRebuild = !passListValid
                        || (sat_store_revision() != passListRev)
                        || (nowJd < (passListJd - 60.0 / 86400.0))
                        || ((nowJd - passListJd) >= SAT_CACHE_TTL_DAYS);

    if (needFullRebuild) {
        refreshListAt(&last_state.time, &last_state.gps_data, true);
    } else {
        /* Update countdowns in O(N) arithmetic (0 ms); only refresh a single sat if it finishes LOS */
        bool needResort = false;
        static double lastElJd = 0.0;
        bool elDue = (nowJd < lastElJd) || ((nowJd - lastElJd) >= (2.0 / 86400.0));
        if (elDue)
            lastElJd = nowJd;
        for (size_t i = 0; i < passCount; ++i) {
            if (!passList[i].hasPass)
                continue;
            int32_t dAos = (int32_t)floor((passList[i].aosJd - nowJd) * 86400.0 + 0.5);
            int32_t dLos = (int32_t)floor((passList[i].losJd - nowJd) * 86400.0 + 0.5);
            passList[i].secToAos = dAos;
            passList[i].secToLos = dLos;
            bool goesLive = !passList[i].inProgress && dAos <= 0 && dLos > 0;
            /* The list shows the live elevation of satellites in view */
            if (goesLive || (elDue && passList[i].inProgress))
                sat_tracker_getElevation(passList[i].satIdx, &last_state.time,
                                         &last_state.gps_data, &passList[i].curElDeg);
            if (goesLive) {
                passList[i].inProgress = true;
                passList[i].pass.inProgress = true;
                needResort = true;
            } else if (passList[i].inProgress && dLos <= 0) {
                sat_tracker_refreshPassItem(&last_state.time, &last_state.gps_data, &passList[i]);
                needResort = true;
            }
        }
        if (needResort)
            sat_tracker_sortPassList(passList, passCount);
    }

    gfx_clearScreen();

    /* Header bar */
    point_t p = { 4, 14 };
    gfx_print(p, FONT_SIZE_8PT, TEXT_ALIGN_LEFT, yellow_fab413, "SATELLITES");

    sat_obs_t obs;
    bool usingGps = false;
    sat_tracker_resolveObs(&last_state.gps_data, &obs, &usingGps);
    point_t pr = { 6, 14 };
    if (last_state.time.year < 24u) {
        gfx_print(pr, FONT_SIZE_6PT, TEXT_ALIGN_RIGHT, sat_red, "NO RTC!");
    } else {
        gfx_print(pr, FONT_SIZE_6PT, TEXT_ALIGN_RIGHT, usingGps ? sat_green : sat_dim,
                  "%s %02d:%02dZ", usingGps ? "GPS" : "QTH",
                  last_state.time.hour, last_state.time.minute);
    }
    gfx_drawHLine(24, 1, color_grey);

    /* Total rows: passCount satellites + 1 trailing "[Sat Settings]" item */
    size_t totalRows = passCount + 1u;
    size_t sel = ui_state->menu_selected;
    if (sel >= totalRows) sel = 0u;

    const int16_t rowH = (CONFIG_SCREEN_HEIGHT >= 300) ? 28 : 16;
    const int16_t topY = 28;
    size_t maxVis = (size_t)((CONFIG_SCREEN_HEIGHT - topY - 22) / rowH);
    if (maxVis < 3u) maxVis = 3u;
    size_t firstRow = (sel >= maxVis) ? (sel - maxVis + 1u) : 0u;

    for (size_t i = 0; i < maxVis && (firstRow + i) < totalRows; ++i) {
        size_t idx = firstRow + i;
        int16_t y = (int16_t)(topY + (int16_t)(i * (size_t)rowH));
        bool isSel = (idx == sel);

        if (isSel) {
            point_t rpos = { 2, y };
            gfx_drawRect(rpos, (uint16_t)(CONFIG_SCREEN_WIDTH - 4),
                         (uint16_t)(rowH - 2), color_white, true);
        }

        color_t fg = isSel ? color_black : color_white;
        int16_t textY = (int16_t)(y + rowH - 8);
        point_t lp = { 8, textY };
        point_t rp = { 8, textY };

        if (idx == passCount) {
            gfx_print(lp, FONT_SIZE_8PT, TEXT_ALIGN_LEFT,
                      isSel ? color_black : yellow_fab413, "Sat Settings (QTH/MinEl)");
            continue;
        }

        const sat_list_item_t *it = &passList[idx];
        gfx_print(lp, FONT_SIZE_8PT, TEXT_ALIGN_LEFT, fg, "%s", it->name);

        char badge[24];
        color_t bCol = fg;
        if (it->inProgress) {
            char cd[12];
            fmtCountdown(cd, sizeof(cd), it->secToLos);
            sniprintf(badge, sizeof(badge), "LIVE %s %d'", cd, (int)it->curElDeg);
            bCol = isSel ? color_black : sat_green;
        } else if (it->hasPass) {
            char cd[12];
            fmtCountdown(cd, sizeof(cd), it->secToAos);
            sniprintf(badge, sizeof(badge), "%s %d'", cd, (int)it->maxElDeg);
            bCol = isSel ? color_black : sat_cyan;
        } else {
            sniprintf(badge, sizeof(badge), ">48h");
            bCol = isSel ? color_black : sat_dim;
        }
        gfx_print(rp, FONT_SIZE_6PT, TEXT_ALIGN_RIGHT, bCol, "%s", badge);
    }

    /* Footer hint */
    gfx_drawHLine((int16_t)(CONFIG_SCREEN_HEIGHT - 20), 1, color_grey);
    point_t fp = { (int16_t)(CONFIG_SCREEN_WIDTH / 2), (int16_t)(CONFIG_SCREEN_HEIGHT - 6) };
    gfx_print(fp, FONT_SIZE_6PT, TEXT_ALIGN_CENTER, sat_dim,
              "ENT:Track *:Upd GPS ESC:Back");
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
    bool isTx = (last_state.rtxStatus == RTX_TX);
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
              "AZ  %3d'", azI);
    ry += 20;
    gfx_print((point_t){ rxCol, ry }, FONT_SIZE_8PT, TEXT_ALIGN_LEFT,
              (elI >= 0) ? sat_green : sat_dim, "EL %+3d'", elI);
    ry += 20;
    gfx_print((point_t){ rxCol, ry }, FONT_SIZE_6PT, TEXT_ALIGN_LEFT, color_white,
              "RNG %4dkm", rngI);
    ry += 17;
    gfx_print((point_t){ rxCol, ry }, FONT_SIZE_6PT, TEXT_ALIGN_LEFT, sat_cyan,
              "MAX %2d' %s", maxI, sn.usingGps ? "GPS" : "QTH");
    ry += 17;
    gfx_print((point_t){ rxCol, ry }, FONT_SIZE_6PT, TEXT_ALIGN_LEFT,
              (sn.ritHz != 0) ? yellow_fab413 : sat_dim,
              "RIT %+ldHz", (long)sn.ritHz);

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
                  sat_dim, "TX --- (RX ONLY)");
    }

    /* Subtone + Power + Status line */
    int16_t infoY = (int16_t)(fY + 60);
    if (sn.txCtcssX10 > 0u) {
        gfx_print((point_t){ 8, infoY }, FONT_SIZE_6PT, TEXT_ALIGN_LEFT, color_white,
                  "CT:%u.%uHz  PWR:%s  SQL:%u",
                  (unsigned)(sn.txCtcssX10 / 10u), (unsigned)(sn.txCtcssX10 % 10u),
                  pwr, (unsigned)last_state.settings.sqlLevel);
    } else {
        gfx_print((point_t){ 8, infoY }, FONT_SIZE_6PT, TEXT_ALIGN_LEFT, color_white,
                  "CT:OFF  PWR:%s  SQL:%u", pwr, (unsigned)last_state.settings.sqlLevel);
    }

    /* Pass window (local clock AOS-LOS + duration) */
    int16_t extraY = (int16_t)(infoY + 19);
    if (last_state.time.year < 24u && CONFIG_SCREEN_HEIGHT >= 300) {
        gfx_print((point_t){ 8, extraY }, FONT_SIZE_6PT, TEXT_ALIGN_LEFT, sat_red,
                  "Sync UTC: GPS / USB / Clock");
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
                  "Pass %02d:%02d-%02d:%02d (%dm)",
                  aosLoc.hour, aosLoc.minute, losLoc.hour, losLoc.minute, durM);
        extraY += 18;
    }

    /* APRS Satellite live banner (when tracking ISS APRS etc.) */
    if (isAprs && CONFIG_SCREEN_HEIGHT >= 300) {
        aprsRxEntry_t latest;
        if (aprs_rxLogGet(0u, &latest)) {
            gfx_print((point_t){ 8, extraY }, FONT_SIZE_6PT, TEXT_ALIGN_LEFT, sat_green,
                      "ARISS RX: %s", latest.src);
        } else {
            gfx_print((point_t){ 8, extraY }, FONT_SIZE_6PT, TEXT_ALIGN_LEFT, sat_cyan,
                      "Path:ARISS [ENT]:Beacon");
        }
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
              sat_dim, "RSSI %ddBm  RIT:Knob #:Pwr", rssiVal);
}

/* --- Screen 3: SETTINGS_SAT (QTH Mode / Grid Preset / Min El / TLE Info) --- */
void _ui_drawSettingsSat(ui_state_t *ui_state)
{
    sat_qth_t qth;
    sat_store_getQth(&qth);

    gfx_clearScreen();
    point_t tp = { (int16_t)(CONFIG_SCREEN_WIDTH / 2), 16 };
    gfx_print(tp, FONT_SIZE_8PT, TEXT_ALIGN_CENTER, yellow_fab413, "Sat Settings");
    gfx_drawHLine(24, 1, color_grey);

    char gridBuf[7];
    aprs_latLonToMaidenhead(qth.manLatMicroDeg, qth.manLonMicroDeg, gridBuf);

    char vals[4][24];
    sniprintf(vals[0], sizeof(vals[0]), "%s", qth.locMode ? "Manual QTH" : "Auto GPS");
    sniprintf(vals[1], sizeof(vals[1]), "%s", gridBuf);
    sniprintf(vals[2], sizeof(vals[2]), "%u deg", (unsigned)qth.minElDeg);
    sniprintf(vals[3], sizeof(vals[3]), "%u sats %u.%03u",
              (unsigned)sat_store_count(), (unsigned)qth.tleYear, (unsigned)qth.tleDay);

    static const char *const names[4] = {
        "Location", "Manual Grid", "Min Elev", "TLE Catalog"
    };

    const int16_t rowH = 30;
    const int16_t topY = 34;
    for (uint8_t i = 0; i < 4u; ++i) {
        int16_t y = (int16_t)(topY + i * rowH);
        bool sel = (ui_state->menu_selected == i);
        if (sel) {
            gfx_drawRect((point_t){ 2, y }, (uint16_t)(CONFIG_SCREEN_WIDTH - 4),
                         (uint16_t)(rowH - 2), color_white, true);
        }
        color_t fg = sel ? color_black : color_white;
        gfx_print((point_t){ 8, (int16_t)(y + 20) }, FONT_SIZE_8PT,
                  TEXT_ALIGN_LEFT, fg, "%s", names[i]);
        gfx_print((point_t){ 8, (int16_t)(y + 19) },
                  FONT_SIZE_6PT, TEXT_ALIGN_RIGHT,
                  sel ? color_black : yellow_fab413, "%s", vals[i]);
    }

    /* Show exact Lat/Lon coordinates at bottom */
    int32_t lat = qth.manLatMicroDeg;
    int32_t lon = qth.manLonMicroDeg;
    int32_t aLat = lat < 0 ? -lat : lat;
    int32_t aLon = lon < 0 ? -lon : lon;
    gfx_print((point_t){ 0, (int16_t)(CONFIG_SCREEN_HEIGHT - 38) },
              FONT_SIZE_6PT, TEXT_ALIGN_CENTER, sat_cyan,
              "QTH: %c%ld.%03ld %c%ld.%03ld",
              (lat < 0) ? 'S' : 'N', (long)(aLat / 1000000), (long)((aLat % 1000000) / 1000),
              (lon < 0) ? 'W' : 'E', (long)(aLon / 1000000), (long)((aLon % 1000000) / 1000));
    gfx_print((point_t){ 0, (int16_t)(CONFIG_SCREEN_HEIGHT - 16) },
              FONT_SIZE_5PT, TEXT_ALIGN_CENTER, sat_dim,
              (ui_state->menu_selected == 3u) ? "Hold ENT:Factory TLE  ESC:Back"
                                              : "ENT:Next  *:Save  ESC:Back");
}

void ui_sat_cycleSetting(uint8_t item)
{
    sat_qth_t qth;
    sat_store_getQth(&qth);

    if (item == 0u) {
        qth.locMode = qth.locMode ? 0u : 1u;
    } else if (item == 1u) {
        /* Cycle through curated Maidenhead Grid presets */
        char curGrid[7];
        aprs_latLonToMaidenhead(qth.manLatMicroDeg, qth.manLonMicroDeg, curGrid);
        size_t nextIdx = 0u;
        for (size_t i = 0; i < NUM_GRID_PRESETS; ++i) {
            if (strncmp(curGrid, gridPresets[i], 4) == 0) {
                nextIdx = (i + 1u) % NUM_GRID_PRESETS;
                break;
            }
        }
        sat_maidenhead_to_latlon(gridPresets[nextIdx],
                                 &qth.manLatMicroDeg, &qth.manLonMicroDeg);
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
        /* Sets the TLE date too: do not write the old QTH copy back */
        sat_store_loadDefaults();
        passListValid = false;
        return;
    }

    sat_store_setQth(&qth);
    passListValid = false;
}
