/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 * 
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include "interfaces/platform.h"
#include "interfaces/cps_io.h"
#include "interfaces/delays.h"
#include <stdio.h>
#include <stdint.h>
#include "ui/ui_default.h"
#include <string.h>
#include "ui/ui_strings.h"
#include "core/utils.h"
#include "core/reflectors.h"
#include "protocols/APRS/aprs.h"
#include "ui/utils.h"

static const color_t color_green = { 40, 220, 80, 255 };
static const color_t color_red   = { 240, 50, 50, 255 };
static const color_t color_dim   = { 150, 150, 150, 255 };
static const color_t color_card  = { 35, 35, 42, 255 };

static const char *_ui_modeShortName(uint8_t mode, uint8_t bw)
{
    switch (mode) {
        case OPMODE_FM:
            return (bw == BW_12_5) ? "NFM" : "FM";
        case OPMODE_M17:
            return "M17";
        case OPMODE_DSTAR:
            return "D-STAR";
        case OPMODE_DMR:
            return "DMR";
        default:
            return "---";
    }
}

void _ui_drawMainBackground()
{
    // Print top bar line of hline_h pixel height
    gfx_drawHLine(layout.top_h, layout.hline_h, color_grey);
    // Print bottom bar line of 1 pixel height
    gfx_drawHLine(CONFIG_SCREEN_HEIGHT - layout.bottom_h - 1, layout.hline_h, color_grey);
}

void _ui_drawMainTop(ui_state_t * ui_state)
{
#if CONFIG_SCREEN_HEIGHT >= 300
    gfx_drawHLine(layout.top_h, layout.hline_h, color_grey);
#endif
#ifdef CONFIG_RTC
    // Print clock on top bar
    datetime_t local_time = utcToLocalTime(last_state.time,
                                           last_state.settings.utc_timezone);
    gfx_print(layout.top_pos, layout.top_font, TEXT_ALIGN_CENTER,
              color_white, "%02d:%02d:%02d", local_time.hour,
              local_time.minute, local_time.second);
#endif
    // If the radio has no built-in battery, print input voltage
#ifdef CONFIG_BAT_NONE
    gfx_print(layout.top_pos, layout.top_font, TEXT_ALIGN_RIGHT,
              color_white,"%u.%uV", last_state.v_bat/1000, (last_state.v_bat % 1000) /100);
#else
    if(last_state.settings.showBatteryIcon) {
        // print battery icon on top bar
        uint16_t bat_width = CONFIG_SCREEN_WIDTH / 8;
        uint16_t bat_height = layout.top_h - (layout.status_v_pad * 2) - 4;
        if (bat_height < 10) bat_height = 10;
        point_t bat_pos = { (int16_t)(CONFIG_SCREEN_WIDTH - bat_width - layout.horizontal_pad),
                            (int16_t)(layout.top_pos.y - bat_height + 1) };
        gfx_drawBattery(bat_pos, bat_width, bat_height, last_state.charge);
    } else {
        // print the battery percentage
        fontSize_t bat_font = (CONFIG_SCREEN_HEIGHT >= 300) ? layout.top_font : FONT_SIZE_6PT;
        point_t bat_pos = { (int16_t)(CONFIG_SCREEN_WIDTH - layout.horizontal_pad),
                            layout.top_pos.y };
        uint16_t w = gfx_getTextWidth(bat_font, "100%");
        bat_pos.x = (int16_t)(CONFIG_SCREEN_WIDTH - layout.horizontal_pad - w);
        color_t bat_col = (last_state.charge < 25) ? color_red : color_white;
        gfx_print(bat_pos, bat_font, TEXT_ALIGN_LEFT,
                  bat_col, "%3d%%", last_state.charge);
    }
#endif

    // Left indicators: Lock, Dual Watch, GPS
    int16_t lx = layout.horizontal_pad;
    if (ui_state->input_locked == true) {
        point_t lp = { lx, layout.top_pos.y };
        gfx_drawSymbol(lp, layout.top_symbol_size, TEXT_ALIGN_LEFT,
                       yellow_fab413, SYMBOL_LOCK);
        lx += 16;
    }
#ifdef CONFIG_GPS
    if (last_state.settings.gps_enabled) {
        point_t gp = { lx, layout.top_pos.y };
        bool fix = (last_state.gps_data.fix_quality > 0 && last_state.gps_data.fix_quality != 6);
        gfx_drawSymbol(gp, layout.top_symbol_size, TEXT_ALIGN_LEFT,
                       fix ? color_green : color_dim,
                       fix ? SYMBOL_CROSSHAIRS_GPS : SYMBOL_CROSSHAIRS);
        lx += 16;
    }
#endif
#if CONFIG_SCREEN_HEIGHT >= 300
    if (last_state.settings.dual_watch) {
        point_t dp = { lx, layout.top_pos.y };
        gfx_print(dp, FONT_SIZE_8PT, TEXT_ALIGN_LEFT, yellow_fab413, "DW");
    }
#endif
}

void _ui_drawBankChannel()
{
    // Print Bank number, channel number and Channel name
    uint16_t b = (last_state.bank_enabled) ? last_state.bank : 0;
    gfx_print(layout.line1_pos, layout.line1_font, TEXT_ALIGN_CENTER,
              color_white, "%01d-%03d: %.12s",
              b, last_state.channel_index + 1, last_state.channel.name);
}

const char* _ui_getToneEnabledString(bool tone_tx_enable, bool tone_rx_enable,
        bool use_abbreviation)
{
    const char *strings[2][4] = {
        {
            currentLanguage->None,
            currentLanguage->Encode,
            currentLanguage->Decode,
            currentLanguage->Both,
        }, {
            "N",
            "T",
            "R",
            "B"
        }
    };

    uint8_t index = (tone_rx_enable << 1) | (tone_tx_enable);
    return strings[use_abbreviation][index];
}

#if CONFIG_SCREEN_HEIGHT >= 300
static void _ui_formatPower(char *buf, size_t len, uint32_t mw)
{
    if (mw < 1000u)
    {
        sniprintf(buf, len, "%umW", (unsigned)mw);
    }
    else
    {
        unsigned int wi = (unsigned int)(mw / 1000u);
        unsigned int wd = (unsigned int)((mw % 1000u) / 100u);
        if (wd == 0u)
            sniprintf(buf, len, "%uW", wi);
        else
            sniprintf(buf, len, "%u.%uW", wi, wd);
    }
}
#endif

void _ui_drawModeInfo(ui_state_t* ui_state)
{
    char bw_str[12] = { 0 };

    switch(last_state.channel.mode)
    {
        case OPMODE_FM:
        {
            rtxStatus_t fmSt = rtx_getCurrentStatus();
            if (fmSt.amActive)
            {
                gfx_print(layout.line2_pos, layout.line2_font, TEXT_ALIGN_CENTER,
                          color_green, "AM AIR [RX]%s",
                          last_state.monitor_en ? " MON" : "");
                break;
            }
            if(last_state.channel.bandwidth == BW_12_5)
                sniprintf(bw_str, sizeof(bw_str), "NFM");
            else if(last_state.channel.bandwidth == BW_25)
                sniprintf(bw_str, sizeof(bw_str), "FM");

            bool tone_tx_enable = last_state.channel.fm.txToneEn;
            bool tone_rx_enable = last_state.channel.fm.rxToneEn;
            if (tone_tx_enable || tone_rx_enable)
            {
                uint16_t tone = ctcss_tone[last_state.channel.fm.txTone];
                gfx_print(layout.line2_pos, layout.line2_font, TEXT_ALIGN_CENTER,
                          yellow_fab413, "%s %d.%d %s", bw_str, (tone / 10),
                          (tone % 10), _ui_getToneEnabledString(tone_tx_enable, tone_rx_enable, true));
            }
            else
            {
                gfx_print(layout.line2_pos, layout.line2_font, TEXT_ALIGN_CENTER,
                          yellow_fab413, "%s%s%s", bw_str,
                          last_state.settings.aprs_en ? " APRS" : "",
                          last_state.monitor_en ? " [MON]" : "");
            }
            break;
        }

        case OPMODE_DMR:
            gfx_print(layout.line2_pos, layout.line2_font, TEXT_ALIGN_CENTER,
                      color_white, "DMR TG%s", "");
            break;

        #ifdef CONFIG_M17
        case OPMODE_M17:
        {
            rtxStatus_t rtxStatus = rtx_getCurrentStatus();

            if(rtxStatus.lsfOk)
            {
                gfx_drawSymbol(layout.line1_pos, layout.line1_symbol_size, TEXT_ALIGN_LEFT,
                               color_green, SYMBOL_CALL_MADE);
                gfx_print(layout.line1_pos, layout.line1_font, TEXT_ALIGN_CENTER,
                          color_green, "%s", rtxStatus.M17_src);

                gfx_drawSymbol(layout.line2_pos, layout.line2_symbol_size, TEXT_ALIGN_LEFT,
                               color_white, SYMBOL_CALL_RECEIVED);
                gfx_print(layout.line2_pos, layout.line2_font, TEXT_ALIGN_CENTER,
                          color_white, "%s", rtxStatus.M17_dst);

                if(rtxStatus.M17_link[0] != '\0')
                {
                    gfx_drawSymbol(layout.line4_pos, layout.line3_symbol_size, TEXT_ALIGN_LEFT,
                                   color_dim, SYMBOL_ACCESS_POINT);
                    gfx_print(layout.line4_pos, layout.line4_font, TEXT_ALIGN_CENTER,
                              color_dim, "%s", rtxStatus.M17_link);
                }

                if(rtxStatus.M17_meta_text[0] != '\0')
                {
                    char msg[18];
                    scrollTextPeek(rtxStatus.M17_meta_text, msg, sizeof(msg),
                                   ui_state->m17_meta_text_scroll_position);
                    long long now = getTick();
                    if(now - ui_state->m17_meta_text_last_scroll_tick >= 100)
                    {
                        scrollTextAdvance(rtxStatus.M17_meta_text, sizeof(msg),
                                          &ui_state->m17_meta_text_scroll_position);
                        ui_state->m17_meta_text_last_scroll_tick = now;
                    }
                    gfx_print(layout.line3_pos, layout.line3_font, TEXT_ALIGN_CENTER,
                              yellow_fab413, "%s", msg);
                }
                else if(rtxStatus.M17_refl[0] != '\0')
                {
                    gfx_drawSymbol(layout.line3_pos, layout.line4_symbol_size, TEXT_ALIGN_LEFT,
                                   yellow_fab413, SYMBOL_NETWORK);
                    gfx_print(layout.line3_pos, layout.line3_font, TEXT_ALIGN_CENTER,
                              yellow_fab413, "%s", rtxStatus.M17_refl);
                }

                if(rtxStatus.M17_meta_text[0] == '\0')
                {
                    ui_state->m17_meta_text_scroll_position = 0;
                }
            }
            else
            {
                const char *dst = NULL;
                if(ui_state->edit_mode)
                    dst = ui_state->new_callsign;
                else if(strnlen(rtxStatus.destination_address, 10) == 0)
                    dst = currentLanguage->broadcast;
                else
                    dst = rtxStatus.destination_address;

                gfx_print(layout.line2_pos, layout.line2_font, TEXT_ALIGN_CENTER,
                          yellow_fab413, "M17 #%s", dst);

#if CONFIG_SCREEN_HEIGHT >= 300
                if (last_state.settings.m17_linked[0] != '\0') {
                    gfx_print(layout.line1_pos, FONT_SIZE_10PT, TEXT_ALIGN_CENTER,
                              color_green, "LINK: %s", last_state.settings.m17_linked);
                }
#endif
            }
            break;
        }
        #endif

        #ifdef CONFIG_DSTAR
        case OPMODE_DSTAR:
        {
            rtxStatus_t rtxStatus = rtx_getCurrentStatus();
            if(rtxStatus.dstarOk)
            {
                gfx_drawSymbol(layout.line1_pos, layout.line1_symbol_size, TEXT_ALIGN_LEFT,
                               color_green, SYMBOL_CALL_MADE);
                if(rtxStatus.DSTAR_my2[0] != '\0')
                    gfx_print(layout.line1_pos, layout.line1_font, TEXT_ALIGN_CENTER,
                              color_green, "%s/%s", rtxStatus.DSTAR_my1, rtxStatus.DSTAR_my2);
                else
                    gfx_print(layout.line1_pos, layout.line1_font, TEXT_ALIGN_CENTER,
                              color_green, "%s", rtxStatus.DSTAR_my1);

                gfx_drawSymbol(layout.line2_pos, layout.line2_symbol_size, TEXT_ALIGN_LEFT,
                               color_white, SYMBOL_CALL_RECEIVED);
                gfx_print(layout.line2_pos, layout.line2_font, TEXT_ALIGN_CENTER,
                          color_white, "%s",
                          rtxStatus.DSTAR_ur[0] ? rtxStatus.DSTAR_ur : "CQCQCQ");

                if(rtxStatus.DSTAR_msg[0] != '\0')
                {
                    gfx_print(layout.line3_pos, layout.line3_font, TEXT_ALIGN_CENTER,
                              yellow_fab413, "%.20s", rtxStatus.DSTAR_msg);
                }
                if(rtxStatus.DSTAR_rpt1[0] != '\0')
                {
                    gfx_drawSymbol(layout.line4_pos, layout.line3_symbol_size, TEXT_ALIGN_LEFT,
                                   color_dim, SYMBOL_ACCESS_POINT);
                    gfx_print(layout.line4_pos, layout.line4_font, TEXT_ALIGN_CENTER,
                              color_dim, "%s", rtxStatus.DSTAR_rpt1);
                }
            }
            else
            {
                const char *ur = (last_state.settings.dstar_urcall[0] != '\0')
                               ? last_state.settings.dstar_urcall
                               : "CQCQCQ";
                gfx_print(layout.line2_pos, layout.line2_font, TEXT_ALIGN_CENTER,
                          yellow_fab413, "D-STAR %s", ur);
#if CONFIG_SCREEN_HEIGHT >= 300
                if (last_state.settings.dstar_linked[0] != '\0') {
                    gfx_print(layout.line1_pos, FONT_SIZE_10PT, TEXT_ALIGN_CENTER,
                              color_green, "LINK: %s", last_state.settings.dstar_linked);
                }
#endif
            }
            break;
        }
        #endif
    }
}

static void _ui_drawFreqAt(freq_t freq, int16_t y, fontSize_t bigFont,
                           fontSize_t smallFont, color_t col)
{
    char freq_str[16] = {0};
    sniprintf(freq_str, sizeof(freq_str), "%03lu.%05lu",
              (unsigned long)(freq / 1000000lu),
              (unsigned long)((freq % 1000000lu) / 10));

    size_t len = strlen(freq_str);
    char main_str[16] = {0};
    char small_str[3] = {0};
    strncpy(main_str, freq_str, len - 2);
    strncpy(small_str, freq_str + len - 2, 2);

    uint16_t main_width  = gfx_getTextWidth(bigFont, main_str);
    uint16_t small_width = gfx_getTextWidth(smallFont, small_str);
    uint16_t total_width = main_width + small_width;
    int16_t start_x = (int16_t)((CONFIG_SCREEN_WIDTH - total_width) / 2);

    point_t main_pos = { start_x, y };
    gfx_print(main_pos, bigFont, TEXT_ALIGN_LEFT, col, "%s", main_str);

    point_t small_pos = { (int16_t)(start_x + main_width + 1), y };
    gfx_print(small_pos, smallFont, TEXT_ALIGN_LEFT, col, "%s", small_str);
}

void _ui_drawFrequency()
{
    bool tx = platform_getPttStatus();
    freq_t freq = tx ? last_state.channel.tx_frequency
                     : last_state.channel.rx_frequency;

    fontSize_t small_font = FONT_SIZE_5PT;
    if (layout.line3_large_font >= FONT_SIZE_24PT)
        small_font = FONT_SIZE_12PT;
    else if (layout.line3_large_font >= FONT_SIZE_18PT)
        small_font = FONT_SIZE_10PT;
    else if (layout.line3_large_font > FONT_SIZE_6PT)
        small_font = (fontSize_t)(layout.line3_large_font - 2);

    _ui_drawFreqAt(freq, layout.line3_large_pos.y, layout.line3_large_font,
                   small_font, tx ? color_red : color_white);
}

#if CONFIG_SCREEN_HEIGHT >= 300
static void _ui_drawTallExtras()
{
    rtxStatus_t curSt = rtx_getCurrentStatus();
    if (curSt.totTripped || curSt.bclBlocked) {
        point_t box = { layout.horizontal_pad, 186 };
        gfx_drawRect(box, CONFIG_SCREEN_WIDTH - 2 * layout.horizontal_pad, 26,
                     color_red, false);
        point_t txt = { 0, 204 };
        gfx_print(txt, FONT_SIZE_10PT, TEXT_ALIGN_CENTER, color_red,
                  curSt.totTripped ? "TOT TIMEOUT - RELEASE PTT" : "BUSY LOCKOUT");
    } else if (refl_hasPendingCommand()) {
        point_t box = { layout.horizontal_pad, 186 };
        gfx_drawRect(box, CONFIG_SCREEN_WIDTH - 2 * layout.horizontal_pad, 26,
                     yellow_fab413, false);
        point_t txt = { 0, 204 };
        gfx_print(txt, FONT_SIZE_10PT, TEXT_ALIGN_CENTER, yellow_fab413,
                  "PTT -> %.9s", refl_getPendingText());
    } else if (last_state.channel.mode == OPMODE_M17
               || last_state.channel.mode == OPMODE_DSTAR) {
        point_t hint = { 0, 206 };
        gfx_print(hint, FONT_SIZE_8PT, TEXT_ALIGN_CENTER, color_dim,
                  "[#] Reflector   [SK2] VFO A/B");
    } else {
        point_t hint = { 0, 206 };
        aprsRxEntry_t aprsLast;
        bool showAprs = last_state.settings.aprs_en && !last_state.monitor_en
                        && aprs_rxLogGet(0, &aprsLast)
                        && (((getTick() - aprsLast.rxTickMs) < 120000ll)
                            || (last_state.channel.rx_frequency == last_state.settings.aprs_freq));
        if (showAprs) {
#ifdef CONFIG_GPS
            bool gpsFix = (last_state.gps_data.fix_quality > 0
                           && last_state.gps_data.fix_quality != 6);
            if (aprsLast.hasPos && gpsFix) {
                uint32_t distTenth = 0;
                uint16_t bearing = 0;
                aprs_calcDistBearing(last_state.gps_data.latitude,
                                     last_state.gps_data.longitude,
                                     aprsLast.latMicroDeg, aprsLast.lonMicroDeg,
                                     &distTenth, &bearing);
                gfx_print(hint, FONT_SIZE_8PT, TEXT_ALIGN_CENTER, color_green,
                          "APRS: %s %lu.%lukm %s", aprsLast.src,
                          (unsigned long)(distTenth / 10u),
                          (unsigned long)(distTenth % 10u),
                          aprs_bearingToCompass(bearing));
            } else
#endif
            {
                const char *txt = aprsLast.comment[0] ? aprsLast.comment : aprsLast.info;
                gfx_print(hint, FONT_SIZE_8PT, TEXT_ALIGN_CENTER, color_green,
                          "APRS: %s %.12s", aprsLast.src, txt);
            }
        } else {
            gfx_print(hint, FONT_SIZE_8PT, TEXT_ALIGN_CENTER, color_dim,
                      "[*] Monitor   [SK2] VFO A/B");
        }
    }

    // Bottom status strip right above the S-Meter
    char pw_buf[10];
    _ui_formatPower(pw_buf, sizeof(pw_buf), last_state.channel.power);

    uint32_t stepKhz = freq_steps[last_state.step_index] / 1000u;
    uint32_t stepRem = (freq_steps[last_state.step_index] % 1000u) / 100u;
    char st_buf[12];
    if (stepRem != 0u)
        sniprintf(st_buf, sizeof(st_buf), "%lu.%luk", (unsigned long)stepKhz, (unsigned long)stepRem);
    else
        sniprintf(st_buf, sizeof(st_buf), "%luk", (unsigned long)stepKhz);

    point_t sbar = { layout.horizontal_pad, 250 };
    gfx_print(sbar, FONT_SIZE_8PT, TEXT_ALIGN_LEFT, color_dim,
              "VFO %c  %s  %s", (last_state.active_vfo == 0u) ? 'A' : 'B',
              pw_buf, st_buf);

    point_t rbar = { (int16_t)(CONFIG_SCREEN_WIDTH - layout.horizontal_pad), 250 };
    char rtxt[16];
    sniprintf(rtxt, sizeof(rtxt), "SQL:%u MIC:%u",
              (unsigned)last_state.settings.sqlLevel,
              (unsigned)last_state.settings.mic_gain);
    rbar.x -= (int16_t)gfx_getTextWidth(FONT_SIZE_8PT, rtxt);
    gfx_print(rbar, FONT_SIZE_8PT, TEXT_ALIGN_LEFT, color_dim, "%s", rtxt);
}

static void _ui_drawVfoCard(uint8_t idx, const channel_t *ch, int16_t topY,
                            bool isSelected, bool isRxActive, bool isTx)
{
    const uint16_t cardH = 100;
    const uint16_t cardW = CONFIG_SCREEN_WIDTH - 2 * layout.horizontal_pad;
    point_t origin = { layout.horizontal_pad, topY };

    gfx_drawRect(origin, cardW, cardH, color_card, true);
    color_t border = isTx ? color_red
                   : (isRxActive ? color_green
                                 : (isSelected ? yellow_fab413 : color_grey));
    gfx_drawRect(origin, cardW, cardH, border, false);

    if (isSelected) {
        point_t bar = { (int16_t)(origin.x + 1), (int16_t)(origin.y + 1) };
        gfx_drawRect(bar, 4, cardH - 2, yellow_fab413, true);
    }

    // Header row: VFO A/B + Mode + Power
    point_t hdr = { (int16_t)(origin.x + 10), (int16_t)(topY + 20) };
    gfx_print(hdr, FONT_SIZE_10PT, TEXT_ALIGN_LEFT,
              isSelected ? yellow_fab413 : color_dim,
              "%c %s", (idx == 0u) ? 'A' : 'B',
              _ui_modeShortName(ch->mode, ch->bandwidth));

    const char *tag = "";
    if (isTx)
        tag = "TX";
    else if (isRxActive)
        tag = "RX";
    else if (ch->mode == OPMODE_FM && (ch->fm.txToneEn || ch->fm.rxToneEn))
        tag = "CTCSS";
    else if (ch->mode == OPMODE_M17 && last_state.settings.m17_linked[0] != '\0')
        tag = last_state.settings.m17_linked;
    else if (ch->mode == OPMODE_DSTAR && last_state.settings.dstar_linked[0] != '\0')
        tag = last_state.settings.dstar_linked;

    if (tag[0] != '\0') {
        uint16_t tw = gfx_getTextWidth(FONT_SIZE_8PT, tag);
        point_t tp = { (int16_t)(origin.x + cardW - 8 - tw), (int16_t)(topY + 20) };
        gfx_print(tp, FONT_SIZE_8PT, TEXT_ALIGN_LEFT,
                  isTx ? color_red : (isRxActive ? color_green : color_dim),
                  "%s", tag);
    }

    // Big 18pt frequency inside card
    freq_t f = isTx ? ch->tx_frequency : ch->rx_frequency;
    _ui_drawFreqAt(f, (int16_t)(topY + 62), FONT_SIZE_18PT, FONT_SIZE_10PT,
                   isTx ? color_red : (isSelected ? color_white : color_dim));

    // Footer inside card: callsign if digital RX, else power/step
    rtxStatus_t st = rtx_getCurrentStatus();
    point_t ftr = { (int16_t)(origin.x + 10), (int16_t)(topY + 88) };
    if (isRxActive && ch->mode == OPMODE_M17 && st.lsfOk) {
        gfx_print(ftr, FONT_SIZE_8PT, TEXT_ALIGN_LEFT, color_green,
                  "%s -> %s", st.M17_src, st.M17_dst);
    } else if (isRxActive && ch->mode == OPMODE_DSTAR && st.dstarOk) {
        gfx_print(ftr, FONT_SIZE_8PT, TEXT_ALIGN_LEFT, color_green,
                  "%s -> %s", st.DSTAR_my1, st.DSTAR_ur);
    } else if (isSelected && refl_hasPendingCommand()) {
        gfx_print(ftr, FONT_SIZE_8PT, TEXT_ALIGN_LEFT, yellow_fab413,
                  "PTT -> %.9s", refl_getPendingText());
    } else {
        char pw_buf[10];
        _ui_formatPower(pw_buf, sizeof(pw_buf), ch->power);
        gfx_print(ftr, FONT_SIZE_8PT, TEXT_ALIGN_LEFT, color_dim,
                  "%s  SQL:%u", pw_buf, (unsigned)last_state.settings.sqlLevel);
    }
}

static void _ui_drawDualWatchVFO()
{
    const channel_t *vfoA = (last_state.active_vfo == 0u) ? &last_state.channel
                                                          : &last_state.vfo_b;
    const channel_t *vfoB = (last_state.active_vfo == 0u) ? &last_state.vfo_b
                                                          : &last_state.channel;
    bool ptt = platform_getPttStatus();
    uint8_t rxVfo = last_state.dw_rx_vfo;
    bool holding = last_state.dw_holding;
    bool txA = ptt && (holding ? (rxVfo == 0u) : (last_state.active_vfo == 0u));
    bool txB = ptt && (holding ? (rxVfo == 1u) : (last_state.active_vfo == 1u));

    _ui_drawVfoCard(0u, vfoA, 42,  (last_state.active_vfo == 0u),
                    holding && (rxVfo == 0u), txA);
    _ui_drawVfoCard(1u, vfoB, 150, (last_state.active_vfo == 1u),
                    holding && (rxVfo == 1u), txB);
}
#endif

void _ui_drawVFOMiddleInput(ui_state_t* ui_state)
{
    uint8_t insert_pos = ui_state->input_position + 3;
    if(ui_state->input_position > 3) insert_pos += 1;
    char input_char = ui_state->input_number + '0';

    if(ui_state->input_set == SET_RX)
    {
        if(ui_state->input_position == 0)
        {
            gfx_print(layout.line2_pos, layout.input_font, TEXT_ALIGN_CENTER,
                      yellow_fab413, ">Rx:%03lu.%04lu",
                      (unsigned long)ui_state->new_rx_frequency/1000000,
                      (unsigned long)(ui_state->new_rx_frequency%1000000)/100);
        }
        else
        {
            if(ui_state->input_position == 1)
                strcpy(ui_state->new_rx_freq_buf, ">Rx:___.____");
            ui_state->new_rx_freq_buf[insert_pos] = input_char;
            gfx_print(layout.line2_pos, layout.input_font, TEXT_ALIGN_CENTER,
                      yellow_fab413, ui_state->new_rx_freq_buf);
        }
        gfx_print(layout.line3_large_pos, layout.input_font, TEXT_ALIGN_CENTER,
                  color_white, " Tx:%03lu.%04lu",
                  (unsigned long)last_state.channel.tx_frequency/1000000,
                  (unsigned long)(last_state.channel.tx_frequency%1000000)/100);
    }
    else if(ui_state->input_set == SET_TX)
    {
        gfx_print(layout.line2_pos, layout.input_font, TEXT_ALIGN_CENTER,
                  color_white, " Rx:%03lu.%04lu",
                  (unsigned long)ui_state->new_rx_frequency/1000000,
                  (unsigned long)(ui_state->new_rx_frequency%1000000)/100);
        if(ui_state->input_position == 0)
        {
            gfx_print(layout.line3_large_pos, layout.input_font, TEXT_ALIGN_CENTER,
                      yellow_fab413, ">Tx:%03lu.%04lu",
                      (unsigned long)ui_state->new_rx_frequency/1000000,
                      (unsigned long)(ui_state->new_rx_frequency%1000000)/100);
        }
        else
        {
            if(ui_state->input_position == 1)
                strcpy(ui_state->new_tx_freq_buf, ">Tx:___.____");
            ui_state->new_tx_freq_buf[insert_pos] = input_char;
            gfx_print(layout.line3_large_pos, layout.input_font, TEXT_ALIGN_CENTER,
                      yellow_fab413, ui_state->new_tx_freq_buf);
        }
    }
}

void _ui_drawMainBottom()
{
    rssi_t   rssi = last_state.rssi;
    uint8_t  squelch = last_state.settings.sqlLevel;
    uint8_t  volume = last_state.volume;
    uint16_t meter_width = CONFIG_SCREEN_WIDTH - 2 * layout.horizontal_pad;
    uint16_t meter_height = layout.bottom_h;
    point_t meter_pos = { (int16_t)layout.horizontal_pad,
                          (int16_t)(CONFIG_SCREEN_HEIGHT - meter_height - layout.bottom_pad) };
    uint8_t mic_level = platform_getMicLevel();
    bool drawVol = (volume > 0) || (last_state.settings.spk_vol_bar != 0);
#if CONFIG_SCREEN_HEIGHT >= 300
    gfx_drawHLine((int16_t)(meter_pos.y - 6), layout.hline_h, color_grey);
#endif
    switch(last_state.channel.mode)
    {
        case OPMODE_FM:
            gfx_drawSmeter(meter_pos,
                           meter_width,
                           meter_height,
                           rssi,
                           squelch,
                           volume,
                           drawVol,
                           yellow_fab413);
            break;
        case OPMODE_DMR:
            gfx_drawSmeterLevel(meter_pos,
                                meter_width,
                                meter_height,
                                rssi,
                                mic_level,
                                volume,
                                drawVol);
            break;
        #ifdef CONFIG_M17
        case OPMODE_M17:
            gfx_drawSmeterLevel(meter_pos,
                                meter_width,
                                meter_height,
                                rssi,
                                mic_level,
                                volume,
                                drawVol);
            break;
        #endif
        #ifdef CONFIG_DSTAR
        case OPMODE_DSTAR:
            gfx_drawSmeterLevel(meter_pos,
                                meter_width,
                                meter_height,
                                rssi,
                                mic_level,
                                volume,
                                drawVol);
            break;
        #endif
    }
}

void _ui_drawMainVFO(ui_state_t* ui_state)
{
    gfx_clearScreen();
    _ui_drawMainTop(ui_state);

#if CONFIG_SCREEN_HEIGHT >= 300
    if (last_state.settings.dual_watch) {
        _ui_drawDualWatchVFO();
        _ui_drawMainBottom();
        return;
    }
#endif

    _ui_drawModeInfo(ui_state);

    #if defined(CONFIG_M17) || defined(CONFIG_DSTAR)
    rtxStatus_t status = rtx_getCurrentStatus();
    bool hideFreq = false;
    #ifdef CONFIG_M17
    if((status.opMode == OPMODE_M17) && (status.lsfOk == true))
        hideFreq = true;
    #endif
    #ifdef CONFIG_DSTAR
    if((status.opMode == OPMODE_DSTAR) && (status.dstarOk == true))
        hideFreq = true;
    #endif
    if(!hideFreq)
    #endif
        _ui_drawFrequency();

#if CONFIG_SCREEN_HEIGHT >= 300
    if (!hideFreq)
        _ui_drawTallExtras();
#endif

    _ui_drawMainBottom();
}

void _ui_drawMainVFOInput(ui_state_t* ui_state)
{
    gfx_clearScreen();
    _ui_drawMainTop(ui_state);
    _ui_drawVFOMiddleInput(ui_state);
    _ui_drawMainBottom();
}

void _ui_drawMainMEM(ui_state_t* ui_state)
{
    gfx_clearScreen();
    _ui_drawMainTop(ui_state);
    _ui_drawModeInfo(ui_state);

    #if defined(CONFIG_M17) || defined(CONFIG_DSTAR)
    rtxStatus_t status = rtx_getCurrentStatus();
    bool hideFreq = false;
    #ifdef CONFIG_M17
    if((status.opMode == OPMODE_M17) && (status.lsfOk == true))
        hideFreq = true;
    #endif
    #ifdef CONFIG_DSTAR
    if((status.opMode == OPMODE_DSTAR) && (status.dstarOk == true))
        hideFreq = true;
    #endif
    if(!hideFreq)
    #endif
    {
        _ui_drawBankChannel();
        _ui_drawFrequency();
    }

    _ui_drawMainBottom();
}
