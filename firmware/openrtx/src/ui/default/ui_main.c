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

#if CONFIG_SCREEN_HEIGHT >= 300
static const char *_ui_modeShortName(uint8_t mode, uint8_t bw)
{
    switch (mode) {
        case OPMODE_FM:
            return (bw == BW_12_5) ? "NFM" : "FM";
        case OPMODE_M17:
            return "M17";
        case OPMODE_DSTAR:
            return "D-Star";
        default:
            return "---";
    }
}
#endif

void _ui_drawMainBackground()
{
    // Print top bar line of hline_h pixel height
    gfx_drawHLine(layout.top_h, layout.hline_h, color_grey);
    // Print bottom bar line of 1 pixel height
    gfx_drawHLine(CONFIG_SCREEN_HEIGHT - layout.bottom_h - 1, layout.hline_h, color_grey);
}

#if CONFIG_SCREEN_HEIGHT >= 300
void _ui_drawBattery()
{
    const int16_t x = layout.horizontal_pad;
    char buf[16];

#ifdef CONFIG_BAT_NONE
    sniprintf(buf, sizeof(buf), "%u.%uV", last_state.v_bat / 1000,
              (last_state.v_bat % 1000) / 100);
#else
    if (last_state.settings.showBatteryIcon) {
        const uint16_t width = 30;
        gfx_drawBattery((point_t){ (int16_t)(CONFIG_SCREEN_WIDTH - x - width), 9 },
                        width, 16, last_state.charge);
        return;
    }
    sniprintf(buf, sizeof(buf), "%u%%", (unsigned)last_state.charge);
#endif

    gfx_print((point_t){ x, 24 }, layout.top_font, TEXT_ALIGN_RIGHT,
              (last_state.charge < 25) ? color_red : color_white, "%s", buf);
}

void _ui_drawMainTop(ui_state_t *ui_state)
{
    const char *mode = _ui_modeShortName(last_state.channel.mode,
                                         last_state.channel.bandwidth);
    if (rtx_getCurrentStatus().amActive)
        mode = "AM";
    if (last_state.settings.dual_watch)
        mode = "Doble";

    _ui_drawTitle(mode);
#ifdef CONFIG_RTC
    // Clock to the left of the battery, which is at most four characters wide
    datetime_t local_time = utcToLocalTime(last_state.time,
                                           last_state.settings.utc_timezone);
    int16_t clock_x = layout.horizontal_pad + 10
                    + (int16_t)gfx_getTextWidth(layout.top_font, "100%");
    gfx_print((point_t){ clock_x, 24 }, layout.top_font, TEXT_ALIGN_RIGHT,
              color_white, "%02d:%02d", local_time.hour, local_time.minute);
#endif

    // Keypad lock and GPS, after the mode
    int16_t x = layout.horizontal_pad
              + (int16_t)gfx_getTextWidth(layout.top_font, mode) + 8;
    if (ui_state->input_locked) {
        gfx_drawSymbol((point_t){ x, 24 }, layout.top_symbol_size, TEXT_ALIGN_LEFT,
                       yellow_fab413, SYMBOL_LOCK);
        x += 18;
    }
#ifdef CONFIG_GPS
    if (last_state.settings.gps_enabled) {
        bool fix = (last_state.gps_data.fix_quality > 0
                    && last_state.gps_data.fix_quality != 6);
        gfx_drawSymbol((point_t){ x, 24 }, layout.top_symbol_size, TEXT_ALIGN_LEFT,
                       fix ? color_green : color_dim,
                       fix ? SYMBOL_CROSSHAIRS_GPS : SYMBOL_CROSSHAIRS);
    }
#endif
}
#else
void _ui_drawMainTop(ui_state_t * ui_state)
{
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
        fontSize_t bat_font = FONT_SIZE_6PT;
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
}
#endif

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

#if CONFIG_SCREEN_HEIGHT < 300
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
                          color_green, "AM aérea%s",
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
            }
            break;
        }
        #endif
    }
}
#endif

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

#if CONFIG_SCREEN_HEIGHT < 300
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
#endif

#if CONFIG_SCREEN_HEIGHT >= 300
/**
 * What the radio is doing, sampled at each pass of the UI.
 */
typedef enum
{
    ACTIVITY_IDLE = 0,
    ACTIVITY_RX,
    ACTIVITY_TX
}
activity_t;

static struct
{
    activity_t kind;
    long long  since;       // Tick of the last change
    // Last station heard on the digital modes
    char       heard_call[10];
    uint8_t    heard_mode;
    long long  heard_tick;
}
activity;

// Caller of the frame being received, NULL if there is none
static const char *_ui_getCaller(const rtxStatus_t *status)
{
#ifdef CONFIG_M17
    if ((status->opMode == OPMODE_M17) && status->lsfOk)
        return status->M17_src;
#endif
#ifdef CONFIG_DSTAR
    if ((status->opMode == OPMODE_DSTAR) && status->dstarOk)
        return status->DSTAR_my1;
#endif
    return NULL;
}

void _ui_updateActivity()
{
    rtxStatus_t status = rtx_getCurrentStatus();
    const char *caller = _ui_getCaller(&status);
    activity_t  kind   = ACTIVITY_IDLE;

    if (platform_getPttStatus() && !status.txDisable)
        kind = ACTIVITY_TX;
    else if ((caller != NULL)
             || ((status.opMode == OPMODE_FM) && rtx_rxSquelchOpen()))
        kind = ACTIVITY_RX;

    long long now = getTick();
    if (kind != activity.kind)
    {
        activity.kind  = kind;
        activity.since = now;
    }

    if ((kind == ACTIVITY_RX) && (caller != NULL) && (caller[0] != '\0'))
    {
        sniprintf(activity.heard_call, sizeof(activity.heard_call), "%s", caller);
        activity.heard_mode = status.opMode;
        activity.heard_tick = now;
    }
}

/*
 * Print a text centered with the largest font that fits the screen
 */
static void _ui_drawFitted(int16_t y, color_t color, const char *text)
{
    static const fontSize_t sizes[] = { FONT_SIZE_24PT, FONT_SIZE_18PT,
                                        FONT_SIZE_16PT, FONT_SIZE_12PT };
    const uint16_t max_width = CONFIG_SCREEN_WIDTH - 12;

    // A text that does not fit takes more than one line
    size_t i = 0;
    while ((i < 3)
           && (gfx_measureText(sizes[i], text, 0, max_width, strlen(text))
               > gfx_measureText(sizes[i], "", 0, max_width, 0)))
        i++;

    gfx_print((point_t){ 0, y }, sizes[i], TEXT_ALIGN_CENTER, color, "%s", text);
}

/*
 * Band below the top bar with the time spent receiving or transmitting
 */
static void _ui_drawActivityBand()
{
    if (activity.kind == ACTIVITY_IDLE)
        return;

    bool     tx  = (activity.kind == ACTIVITY_TX);
    color_t  fg  = tx ? color_white : color_black;
    unsigned sec = (unsigned)((getTick() - activity.since) / 1000);
    const char *text = tx ? "TRANSMITE" : "RECIBE";
    if (!tx && last_state.monitor_en)
        text = "MONITOR";

    gfx_drawRect((point_t){ 0, 34 }, CONFIG_SCREEN_WIDTH, 30,
                 tx ? color_red : color_green, true);
    gfx_print((point_t){ layout.horizontal_pad, 56 }, FONT_SIZE_10PT,
              TEXT_ALIGN_LEFT, fg, "%s", text);
    gfx_print((point_t){ layout.horizontal_pad, 56 }, FONT_SIZE_10PT,
              TEXT_ALIGN_RIGHT, fg, "%u:%02u", sec / 60u, sec % 60u);
}

static void _ui_drawCard(int16_t y, uint16_t height)
{
    gfx_drawRect((point_t){ layout.horizontal_pad, y },
                 CONFIG_SCREEN_WIDTH - 2 * layout.horizontal_pad, height,
                 color_card, true);
}

/*
 * Card with a heading and a line that stands out
 */
static void _ui_drawNotice(color_t color, const char *heading, const char *text)
{
    _ui_drawCard(176, 62);
    gfx_drawRect((point_t){ layout.horizontal_pad, 176 },
                 CONFIG_SCREEN_WIDTH - 2 * layout.horizontal_pad, 62, color,
                 false);
    gfx_print((point_t){ 20, 197 }, FONT_SIZE_8PT, TEXT_ALIGN_LEFT, color_soft,
              "%s", heading);
    gfx_print((point_t){ 20, 225 }, FONT_SIZE_12PT, TEXT_ALIGN_LEFT, color,
              "%s", text);
}

/*
 * Card with the last station heard, no matter the mode
 * Returns false if there was none
 */
static bool _ui_drawLastHeard()
{
    const char *call  = activity.heard_call;
    long long   tick  = activity.heard_tick;
    char        detail[20];
    sniprintf(detail, sizeof(detail), "%s",
              _ui_modeShortName(activity.heard_mode, BW_25));

    aprsRxEntry_t aprs;
    if (last_state.settings.aprs_en && aprs_rxLogGet(0, &aprs)
        && ((call[0] == '\0') || (aprs.rxTickMs > tick)))
    {
        call = aprs.src;
        tick = aprs.rxTickMs;
        sniprintf(detail, sizeof(detail), "APRS");
#ifdef CONFIG_GPS
        bool fix = (last_state.gps_data.fix_quality > 0
                    && last_state.gps_data.fix_quality != 6);
        if (aprs.hasPos && fix)
        {
            uint32_t dist    = 0;
            uint16_t bearing = 0;
            aprs_calcDistBearing(last_state.gps_data.latitude,
                                 last_state.gps_data.longitude,
                                 aprs.latMicroDeg, aprs.lonMicroDeg, &dist,
                                 &bearing);
            sniprintf(detail, sizeof(detail), "%lu km %s",
                      (unsigned long)((dist + 5u) / 10u),
                      aprs_bearingToCompass(bearing));
        }
#endif
    }

    if (call[0] == '\0')
        return false;

    unsigned long sec = (unsigned long)((getTick() - tick) / 1000);
    char age[20];
    if (sec < 60u)
        sniprintf(age, sizeof(age), "%lu s", sec);
    else if (sec < 3600u)
        sniprintf(age, sizeof(age), "%lu min", sec / 60u);
    else
        sniprintf(age, sizeof(age), "%lu h", sec / 3600u);

    _ui_drawCard(176, 62);
    gfx_print((point_t){ 20, 197 }, FONT_SIZE_8PT, TEXT_ALIGN_LEFT, color_soft,
              "Último, hace %s", age);
    gfx_print((point_t){ 20, 225 }, FONT_SIZE_12PT, TEXT_ALIGN_LEFT, color_green,
              "%s", call);
    gfx_print((point_t){ 20, 225 }, FONT_SIZE_8PT, TEXT_ALIGN_RIGHT, color_soft,
              "%s", detail);
    return true;
}

/*
 * Line below the frequency: tone and shift on FM, destination on the others
 */
static void _ui_drawChannelDetails()
{
    const channel_t *ch = &last_state.channel;
    const point_t pos = { 0, 163 };
    char buf[40];

    if (ch->mode != OPMODE_FM)
    {
        bool dstar = (ch->mode == OPMODE_DSTAR);
        const char *dest   = dstar ? last_state.settings.dstar_urcall
                                   : last_state.settings.m17_dest;
        const char *linked = dstar ? last_state.settings.dstar_linked
                                   : last_state.settings.m17_linked;
        if (linked[0] != '\0')
            gfx_print(pos, FONT_SIZE_10PT, TEXT_ALIGN_CENTER, color_green,
                      "Enlazado a %s", linked);
        else
            gfx_print(pos, FONT_SIZE_10PT, TEXT_ALIGN_CENTER, color_soft,
                      "Para %s", dest[0] ? dest
                                         : (dstar ? "CQCQCQ"
                                                  : currentLanguage->broadcast));
        return;
    }

    size_t len = 0;
    buf[0] = '\0';
    if (ch->fm.txToneEn || ch->fm.rxToneEn)
    {
        uint16_t tone = ctcss_tone[ch->fm.txTone];
        const char *use = !ch->fm.rxToneEn ? "T" : (!ch->fm.txToneEn ? "R" : "TR");
        len = (size_t)sniprintf(buf, sizeof(buf), "%s %u.%u", use, tone / 10u,
                                tone % 10u);
    }

    int32_t shift = (int32_t)ch->tx_frequency - (int32_t)ch->rx_frequency;
    if (shift != 0)
    {
        uint32_t khz = (uint32_t)((shift < 0) ? -shift : shift) / 1000u;
        len += (size_t)sniprintf(buf + len, sizeof(buf) - len, "%s%c%luk",
                                 (len > 0) ? "   " : "", (shift < 0) ? '-' : '+',
                                 (unsigned long)khz);
    }

    if (last_state.settings.aprs_en)
        sniprintf(buf + len, sizeof(buf) - len, "%sAPRS", (len > 0) ? "   " : "");

    gfx_print(pos, FONT_SIZE_10PT, TEXT_ALIGN_CENTER, color_soft, "%s", buf);
}

/*
 * Frequency screen: idle, transmitting, or receiving a signal without caller
 */
static void _ui_drawChannelScreen(const rtxStatus_t *status, const char *name)
{
    const channel_t *ch = &last_state.channel;
    bool tx = (activity.kind == ACTIVITY_TX);

    gfx_print((point_t){ 0, 90 }, FONT_SIZE_16PT, TEXT_ALIGN_CENTER,
              yellow_fab413, "%s", name);
    _ui_drawFreqAt(tx ? ch->tx_frequency : ch->rx_frequency, 138, FONT_SIZE_24PT,
                   FONT_SIZE_12PT, tx ? color_red : color_white);
    _ui_drawChannelDetails();

    if (status->totTripped)
        _ui_drawNotice(color_red, "Tiempo máximo cumplido", "Soltá el PTT");
    else if (status->bclBlocked)
        _ui_drawNotice(color_red, "No se transmite", "Canal ocupado");
    else if (refl_hasPendingCommand())
        _ui_drawNotice(yellow_fab413, "Apretá el PTT para mandar",
                       refl_getPendingText());
    else if (!_ui_drawLastHeard())
        gfx_print((point_t){ 0, 210 }, FONT_SIZE_8PT, TEXT_ALIGN_CENTER,
                  color_dim, "%s",
                  (ch->mode == OPMODE_FM) ? "*: monitor   SK2: VFO A/B"
                                          : "#: reflector   SK2: VFO A/B");
}

static void _ui_drawCardRow(int16_t y, const char *name, const char *value)
{
    gfx_print((point_t){ 20, y }, FONT_SIZE_10PT, TEXT_ALIGN_LEFT, color_soft,
              "%s", name);
    gfx_print((point_t){ 20, y }, FONT_SIZE_10PT, TEXT_ALIGN_RIGHT, color_white,
              "%s", value);
}

/*
 * Reception of a digital transmission: who is calling, and through where
 */
static void _ui_drawCallerScreen(const rtxStatus_t *status, const char *caller)
{
    char        call[20];
    const char *text = "";
    const char *dest = "";
    const char *via  = "";

    sniprintf(call, sizeof(call), "%s", caller);

#ifdef CONFIG_DSTAR
    if (status->opMode == OPMODE_DSTAR)
    {
        if (status->DSTAR_my2[0] != '\0')
            sniprintf(call, sizeof(call), "%s/%s", caller, status->DSTAR_my2);
        text = status->DSTAR_msg;
        dest = status->DSTAR_ur[0] ? status->DSTAR_ur : "CQCQCQ";
        via  = status->DSTAR_rpt1;
    }
#endif
#ifdef CONFIG_M17
    if (status->opMode == OPMODE_M17)
    {
        text = status->M17_meta_text;
        dest = status->M17_dst;
        via  = status->M17_refl[0] ? status->M17_refl : status->M17_link;
    }
#endif

    _ui_drawFitted(110, color_white, call);

    // Texts longer than the screen scroll
    static size_t    scroll_pos  = 0;
    static long long scroll_tick = 0;
    char line[21];
    if (strlen(text) < sizeof(line))
    {
        scroll_pos = 0;
        sniprintf(line, sizeof(line), "%s", text);
    }
    else
    {
        scrollTextPeek(text, line, sizeof(line), scroll_pos);
        long long now = getTick();
        if ((now - scroll_tick) >= 100)
        {
            scrollTextAdvance(text, sizeof(line), &scroll_pos);
            scroll_tick = now;
        }
    }
    gfx_print((point_t){ 0, 146 }, FONT_SIZE_10PT, TEXT_ALIGN_CENTER,
              yellow_fab413, "%s", line);

    _ui_drawCard(166, 72);
    _ui_drawCardRow(191, "Para", dest);
    _ui_drawCardRow(223, "Por", via[0] ? via : "Directo");
}

/*
 * Power, bandwidth and squelch, above the signal meter
 */
static void _ui_drawStatusLine(bool with_frequency)
{
    const channel_t *ch = &last_state.channel;
    const int16_t y = 264;
    char power[12];
    _ui_formatPower(power, sizeof(power), ch->power);

    if (with_frequency)
    {
        gfx_print((point_t){ layout.horizontal_pad, y }, FONT_SIZE_10PT,
                  TEXT_ALIGN_LEFT, color_white, "%lu.%03lu",
                  (unsigned long)(ch->rx_frequency / 1000000u),
                  (unsigned long)((ch->rx_frequency % 1000000u) / 1000u));
    }
    else
    {
        gfx_print((point_t){ layout.horizontal_pad, y }, FONT_SIZE_10PT,
                  TEXT_ALIGN_LEFT, color_white, "%s", power);
        if (ch->mode == OPMODE_FM)
            gfx_print((point_t){ 0, y }, FONT_SIZE_10PT, TEXT_ALIGN_CENTER,
                      color_white, "%s",
                      (ch->bandwidth == BW_12_5) ? "12.5k" : "25k");
    }

    gfx_print((point_t){ layout.horizontal_pad, y }, FONT_SIZE_10PT,
              TEXT_ALIGN_RIGHT, color_white, "SQL %u",
              (unsigned)last_state.settings.sqlLevel);
}

static void _ui_drawTallMain(const char *name)
{
    rtxStatus_t status = rtx_getCurrentStatus();
    const char *caller = _ui_getCaller(&status);
    bool receiving = (activity.kind == ACTIVITY_RX) && (caller != NULL);

    _ui_drawActivityBand();
    if (receiving)
        _ui_drawCallerScreen(&status, caller);
    else
        _ui_drawChannelScreen(&status, name);
    _ui_drawStatusLine(receiving);
}

/*
 * Signal meter, with the volume above it. While transmitting on the digital
 * modes the same bar shows the microphone level.
 */
void _ui_drawMainBottom()
{
    const int16_t  x     = layout.horizontal_pad;
    const int16_t  y     = 282;
    const uint16_t width = CONFIG_SCREEN_WIDTH - 2 * layout.horizontal_pad;
    const bool     fm    = (last_state.channel.mode == OPMODE_FM);

    uint16_t volume = (width * last_state.volume) / 255;
    if (last_state.settings.spk_vol_bar && (volume > 2))
        gfx_drawRect((point_t){ x, (int16_t)(y - 6) }, volume, 3, color_soft,
                     true);

    uint16_t level = (rssiToSlevel(last_state.rssi) * width) / 11;
    color_t  color = yellow_fab413;
    if (activity.kind == ACTIVITY_RX)
        color = color_green;
    if ((activity.kind == ACTIVITY_TX) && !fm)
    {
        level = (width * platform_getMicLevel()) / 255;
        color = color_red;
    }

    gfx_drawRect((point_t){ x, y }, width, 10, color_card, true);
    if (level > 0)
        gfx_drawRect((point_t){ x, y }, level, 10, color, true);

    // Squelch threshold
    if (fm && (last_state.settings.sqlLevel > 0))
    {
        int16_t mark = x + (int16_t)((width * last_state.settings.sqlLevel) / 15);
        gfx_drawRect((point_t){ (int16_t)(mark - 2), (int16_t)(y - 2) }, 2, 14,
                     color_white, true);
    }

    for (uint8_t s = 1; s <= 9; s += 2)
        gfx_print((point_t){ (int16_t)(x + (width * s) / 11 - 4), 308 },
                  FONT_SIZE_8PT, TEXT_ALIGN_LEFT, color_soft, "%u", s);
    gfx_print((point_t){ x, 308 }, FONT_SIZE_8PT, TEXT_ALIGN_RIGHT, color_red,
              "+20");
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
                  "%s a %s", st.M17_src, st.M17_dst);
    } else if (isRxActive && ch->mode == OPMODE_DSTAR && st.dstarOk) {
        gfx_print(ftr, FONT_SIZE_8PT, TEXT_ALIGN_LEFT, color_green,
                  "%s a %s", st.DSTAR_my1, st.DSTAR_ur);
    } else if (isSelected && refl_hasPendingCommand()) {
        gfx_print(ftr, FONT_SIZE_8PT, TEXT_ALIGN_LEFT, yellow_fab413,
                  "PTT: %.9s", refl_getPendingText());
    } else {
        char pw_buf[10];
        _ui_formatPower(pw_buf, sizeof(pw_buf), ch->power);
        gfx_print(ftr, FONT_SIZE_8PT, TEXT_ALIGN_LEFT, color_dim,
                  "%s  SQL %u", pw_buf, (unsigned)last_state.settings.sqlLevel);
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

#if CONFIG_SCREEN_HEIGHT < 300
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
#endif

void _ui_drawMainVFO(ui_state_t* ui_state)
{
    gfx_clearScreen();
    _ui_drawMainTop(ui_state);

#if CONFIG_SCREEN_HEIGHT >= 300
    if (last_state.settings.dual_watch)
        _ui_drawDualWatchVFO();
    else
        _ui_drawTallMain((last_state.active_vfo == 0u) ? "VFO A" : "VFO B");
#else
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
#if CONFIG_SCREEN_HEIGHT >= 300
    _ui_drawTallMain(last_state.channel.name);
#else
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
#endif

    _ui_drawMainBottom();
}
