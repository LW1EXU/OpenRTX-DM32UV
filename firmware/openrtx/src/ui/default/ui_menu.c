/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 * 
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include <stdio.h>
#include <string.h>
#include <stdlib.h>
#include <inttypes.h>
#include "core/utils.h"
#include "ui/ui_default.h"
#include "interfaces/nvmem.h"
#include "interfaces/cps_io.h"
#include "interfaces/platform.h"
#include "interfaces/delays.h"
#include "core/memory_profiling.h"
#include "ui/ui_strings.h"
#include "core/voicePromptUtils.h"
#include "core/reflectors.h"
#include "protocols/APRS/aprs.h"

#ifdef PLATFORM_DM32UV
extern bool radio_dm32uv_isRfB(void);
extern uint8_t radio_dm32uv_getNoiseRaw(void);
extern int16_t radio_dm32uv_getRssiRaw(void);
extern const char *radio_dm32uv_calSource(void);
extern uint16_t radio_dm32uv_getPowerDrive(uint32_t hz, uint32_t mw);
extern uint16_t platform_dm32uv_getAdcRaw(uint8_t channel);
#endif

#ifdef PLATFORM_TTWRPLUS
#include "drivers/baseband/SA8x8.h"
#endif

/* UI main screen helper functions, their implementation is in "ui_main.c" */
extern void _ui_drawMainBottom();
extern const char* _ui_getToneEnabledString(bool tone_tx_enable,
                            bool tone_rx_enable, bool use_abbreviation);

static char priorSelectedMenuName[MAX_ENTRY_LEN] = "\0";
static char priorSelectedMenuValue[MAX_ENTRY_LEN] = "\0";
static bool priorEditMode = false;
static uint32_t lastValueUpdate=0;

const char *display_timer_values[] =
{
    "No",
    "5 s",
    "10 s",
    "15 s",
    "20 s",
    "25 s",
    "30 s",
    "1 min",
    "2 min",
    "3 min",
    "4 min",
    "5 min",
    "15 min",
    "30 min",
    "45 min",
    "1 hora"
};
void _ui_reset_menu_anouncement_tracking()
 {
     *priorSelectedMenuName='\0';
     *priorSelectedMenuValue='\0';
 }

static bool DidSelectedMenuItemChange(char* menuName, char* menuValue)
{
    // menu name can't be empty.
    if ((menuName == NULL) || (*menuName == '\0'))
        return false;

    // If value is supplied it can't be empty but it does not have to be supplied.
    if ((menuValue != NULL) && (*menuValue == '\0'))
        return false;

    if (strcmp(menuName, priorSelectedMenuName) != 0)
    {
        strcpy(priorSelectedMenuName, menuName);
        if (menuValue != NULL)
            strcpy(priorSelectedMenuValue, menuValue);
        else
            *priorSelectedMenuValue = '\0'; // reset it since we've changed menu item.

        return true;
    }

    if ((menuValue != NULL) && (strcmp(menuValue, priorSelectedMenuValue) != 0))
    {
        // avoid chatter when value changes rapidly!
    uint32_t now=getTick();

        uint32_t interval=now - lastValueUpdate;
        lastValueUpdate = now;
        if (interval < 1000)
            return false;
        strcpy(priorSelectedMenuValue, menuValue);
        return true;
    }

    return false;
}
/*
Normally we determine if we should say the word menu if a menu entry has no
associated value that can be changed.
There are some menus however with no associated value which are not submenus,
e.g. the entries under Channels, contacts, Info,
which are navigable but not modifyable.
*/
static bool ScreenContainsReadOnlyEntries(int menuScreen)
{
    switch (menuScreen)
    {
    case MENU_CHANNEL:
    case MENU_CONTACTS:
    case MENU_APRS:
    case MENU_INFO:
        return true;
    }
    return false;
}

static void announceMenuItemIfNeeded(char* name, char* value, bool editMode)
{
    if (state.settings.vpLevel < vpLow)
        return;

    if ((name == NULL) || (*name == '\0'))
        return;

    if (DidSelectedMenuItemChange(name, value) == false)
        return;

    // Stop any prompt in progress and/or clear the buffer.
    vp_flush();

    vp_announceText(name, vpqDefault);
// We determine if we should say the word Menu as follows:
// The name has no  associated value ,
// i.e. does not represent a modifyable name/value pair.
// We're not in edit mode.
// The screen is navigable but entries  are readonly.
    if (!value && !editMode && !ScreenContainsReadOnlyEntries(state.ui_screen))
        vp_queueStringTableEntry(&currentLanguage->menu);

    if (editMode)
        vp_queuePrompt(PROMPT_EDIT);
    if ((value != NULL) && (*value != '\0'))
        vp_announceText(value, vpqDefault);

    vp_play();
}

#if CONFIG_SCREEN_HEIGHT >= 300
#define LIST_TOP_Y      58  // Baseline of the first row
#define LIST_ROW_H      31
#define LIST_ROWS       8
#define LIST_MARGIN     14
#define LIST_VALUE_FONT FONT_SIZE_10PT
#else
#define LIST_TOP_Y      (layout.line1_pos.y)
#define LIST_ROW_H      (layout.menu_h)
#define LIST_ROWS       ((CONFIG_SCREEN_HEIGHT - 1 - layout.line1_pos.y) / layout.menu_h + 1)
#define LIST_MARGIN     (layout.horizontal_pad)
#define LIST_VALUE_FONT (layout.menu_font)
#endif

void _ui_drawTitle(const char *title)
{
#if CONFIG_SCREEN_HEIGHT >= 300
    point_t pos = { layout.horizontal_pad, 24 };
    gfx_print(pos, layout.top_font, TEXT_ALIGN_LEFT, yellow_fab413, "%s", title);
    _ui_drawBattery();
    gfx_drawHLine(33, 1, color_grey);
#else
    gfx_print(layout.top_pos, layout.top_font, TEXT_ALIGN_CENTER, color_white,
              "%s", title);
#endif
}

#if CONFIG_SCREEN_HEIGHT >= 300
/*
 * Footer hint. It may start with the icon printed on the key: the colors of the
 * keys are not the same on every unit, the icons are.
 */
static void _ui_drawHint(int16_t x, const char *text)
{
    static const uint16_t house[11] =
    {
        0x020, 0x070, 0x0F8, 0x1DC, 0x38E, 0x777, 0x2FA, 0x0F8, 0x0D8, 0x0D8, 0x0D8
    };
    const int16_t top = 297;

    if (*text == KEY_ICON_MENU[0])
    {
        for (int16_t y = 0; y < 3; y++)
        {
            point_t dot = { x, (int16_t) (top + 1 + y * 4) };
            point_t bar = { (int16_t) (x + 4), dot.y };
            gfx_drawRect(dot, 2, 2, yellow_fab413, true);
            gfx_drawRect(bar, 9, 2, yellow_fab413, true);
        }
    }
    else if (*text == KEY_ICON_BACK[0])
    {
        for (int16_t y = 0; y < 11; y++)
        {
            for (int16_t i = 0; i < 11; i++)
            {
                if (house[y] & (0x400 >> i))
                    gfx_setPixel((point_t) { (int16_t) (x + 1 + i), (int16_t) (top + y) },
                                 yellow_fab413);
            }
        }
    }
    else
    {
        gfx_print((point_t) { x, 309 }, FONT_SIZE_8PT, TEXT_ALIGN_LEFT, color_soft,
                  "%s", text);
        return;
    }

    gfx_print((point_t) { (int16_t) (x + KEY_ICON_W), 309 }, FONT_SIZE_8PT,
              TEXT_ALIGN_LEFT, color_soft, "%s", text + 1);
}
#endif

void _ui_drawFooter(const char *left, const char *right)
{
#if CONFIG_SCREEN_HEIGHT >= 300
    gfx_drawHLine(290, 1, color_grey);
    _ui_drawHint(layout.horizontal_pad, left);
    if (right != NULL)
    {
        bool icon = (*right == KEY_ICON_MENU[0]) || (*right == KEY_ICON_BACK[0]);
        int16_t w = (int16_t) gfx_getTextWidth(FONT_SIZE_8PT, icon ? right + 1 : right);
        if (icon)
            w += KEY_ICON_W;
        _ui_drawHint((int16_t) (CONFIG_SCREEN_WIDTH - layout.horizontal_pad - w), right);
    }
#else
    (void) left;
    (void) right;
#endif
}

static void _ui_drawMenuFooter()
{
    _ui_drawFooter(KEY_ICON_MENU "entrar", KEY_ICON_BACK "volver");
}

static void _ui_drawValuesFooter(const ui_state_t *ui_state)
{
    if (ui_state->edit_mode)
        _ui_drawFooter("Perilla: ajustar", KEY_ICON_MENU "listo");
    else
        _ui_drawFooter(KEY_ICON_MENU "cambiar", KEY_ICON_BACK "volver");
}

/*
 * Draw a row of a menu.
 * If we are in edit mode, the selected row is a hollow rectangle.
 */
static void _ui_drawMenuRow(int16_t y, const char *name, const char *value,
                            bool selected, bool edit_mode)
{
#if CONFIG_SCREEN_HEIGHT >= 300
    const color_t   select_color = yellow_fab413;
    const point_t   rect_pos = { 6, (int16_t)(y - 22) };
    const uint16_t  rect_w = CONFIG_SCREEN_WIDTH - 12;
    const uint16_t  rect_h = LIST_ROW_H - 1;
    color_t         value_color = color_soft;
#else
    const color_t   select_color = color_white;
    const point_t   rect_pos = { (int16_t)(layout.horizontal_pad - 4),
                                 (int16_t)(y - layout.menu_h + 3) };
    const uint16_t  rect_w = CONFIG_SCREEN_WIDTH - 2 * (layout.horizontal_pad - 4);
    const uint16_t  rect_h = layout.menu_h;
    color_t         value_color = color_white;
#endif
    color_t text_color = color_white;

    if (selected)
    {
        gfx_drawRect(rect_pos, rect_w, rect_h, select_color, !edit_mode);
        text_color  = edit_mode ? color_white : color_black;
        value_color = edit_mode ? select_color : color_black;
    }

    point_t    pos  = { LIST_MARGIN, y };
    fontSize_t font = layout.menu_font;

    // A long name leaves room to its value using a smaller font
    if (value[0] != '\0'
        && (gfx_getTextWidth(font, name)
            + gfx_getTextWidth(LIST_VALUE_FONT, value) + 2 * LIST_MARGIN + 6)
               > CONFIG_SCREEN_WIDTH)
        font = LIST_VALUE_FONT;

    gfx_print(pos, font, TEXT_ALIGN_LEFT, text_color, "%s", name);
    if (value[0] != '\0')
    {
        // The same for a long value, like the version of a test build
        fontSize_t value_font = LIST_VALUE_FONT;
        if ((gfx_getTextWidth(font, name) + gfx_getTextWidth(value_font, value)
             + 2 * LIST_MARGIN + 6) > CONFIG_SCREEN_WIDTH)
            value_font = FONT_SIZE_6PT;
        gfx_print(pos, value_font, TEXT_ALIGN_RIGHT, value_color, "%s", value);
    }
}

void _ui_drawMenuList(uint8_t selected, int (*getCurrentEntry)(char *buf, uint8_t max_len, uint8_t index))
{
    char entry_buf[MAX_ENTRY_LEN] = "";
    // If selection is off the screen, scroll screen
    uint8_t rows   = LIST_ROWS;
    uint8_t scroll = (selected >= rows) ? (selected - rows + 1) : 0;

    for(uint8_t item = 0; item < rows; item++)
    {
        uint8_t index = item + scroll;
        // Call function pointer to get current menu entry string
        if((*getCurrentEntry)(entry_buf, sizeof(entry_buf), index) != 0)
            break;

        if(index == selected)
            announceMenuItemIfNeeded(entry_buf, NULL, false);
        _ui_drawMenuRow(LIST_TOP_Y + item * LIST_ROW_H, entry_buf, "",
                        index == selected, false);
    }
}

void _ui_drawMenuListValue(ui_state_t* ui_state, uint8_t selected,
                           int (*getCurrentEntry)(char *buf, uint8_t max_len, uint8_t index),
                           int (*getCurrentValue)(char *buf, uint8_t max_len, uint8_t index))
{
    char entry_buf[MAX_ENTRY_LEN] = "";
    char value_buf[MAX_ENTRY_LEN] = "";
    // If selection is off the screen, scroll screen
    uint8_t rows   = LIST_ROWS;
    uint8_t scroll = (selected >= rows) ? (selected - rows + 1) : 0;

    for(uint8_t item = 0; item < rows; item++)
    {
        uint8_t index = item + scroll;
        // Call function pointers to get current entry and value strings
        if((*getCurrentEntry)(entry_buf, sizeof(entry_buf), index) != 0)
            break;
        if((*getCurrentValue)(value_buf, sizeof(value_buf), index) != 0)
            break;

        if(index == selected)
        {
            bool editModeChanged = priorEditMode != ui_state->edit_mode;
            priorEditMode = ui_state->edit_mode;
            // force the menu item to be spoken  when the edit mode changes.
            // E.g. when pressing Enter on Display Brightness etc.
            if (editModeChanged)
                priorSelectedMenuName[0]='\0';
            // If in edit mode, only want to speak the char being entered,
            // not repeat the entire display.
            if (!ui_state->edit_mode || editModeChanged)
                announceMenuItemIfNeeded(entry_buf, value_buf, ui_state->edit_mode);
        }
        _ui_drawMenuRow(LIST_TOP_Y + item * LIST_ROW_H, entry_buf, value_buf,
                        index == selected, ui_state->edit_mode);
    }
}

int _ui_getMenuTopEntryName(char *buf, uint8_t max_len, uint8_t index)
{
    if(index >= menu_num) return -1;
    sniprintf(buf, max_len, "%s", menu_items[index]);
    return 0;
}

int _ui_getSettingsEntryName(char *buf, uint8_t max_len, uint8_t index)
{
    if(index >= settings_num) return -1;
    sniprintf(buf, max_len, "%s", settings_items[index]);
    return 0;
}

static int _ui_getModesEntryName(char *buf, uint8_t max_len, uint8_t index)
{
    if(index >= settings_modes_num) return -1;
    sniprintf(buf, max_len, "%s", settings_modes_items[index]);
    return 0;
}

static int _ui_getSystemEntryName(char *buf, uint8_t max_len, uint8_t index)
{
    if(index >= settings_system_num) return -1;
    sniprintf(buf, max_len, "%s", settings_system_items[index]);
    return 0;
}

int _ui_getDisplayEntryName(char *buf, uint8_t max_len, uint8_t index)
{
    if(index >= display_num) return -1;
    sniprintf(buf, max_len, "%s", display_items[index]);
    return 0;
}

int _ui_getDisplayValueName(char *buf, uint8_t max_len, uint8_t index)
{
    if(index >= display_num) return -1;
    uint8_t value = 0;
    switch(index)
    {
#ifdef CONFIG_SCREEN_BRIGHTNESS
        case D_BRIGHTNESS:
            value = last_state.settings.brightness;
            break;
#endif
#ifdef CONFIG_SCREEN_CONTRAST
        case D_CONTRAST:
            value = last_state.settings.contrast;
            break;
#endif
        case D_TIMER:
            sniprintf(buf, max_len, "%s",
                     display_timer_values[last_state.settings.display_timer]);
            return 0;
        case D_DIM:
            if (last_state.settings.display_dim == 0u)
                sniprintf(buf, max_len, "%s", currentLanguage->off);
            else
                sniprintf(buf, max_len, "%u%%", (unsigned)last_state.settings.display_dim);
            return 0;
        case D_BATTERY:
            sniprintf(buf, max_len, "%s",
                     (last_state.settings.showBatteryIcon) ?
                     currentLanguage->on :
                     currentLanguage->off);
	    return 0;
    }
    sniprintf(buf, max_len, "%d", value);
    return 0;
}

#ifdef CONFIG_GPS
int _ui_getSettingsGPSEntryName(char *buf, uint8_t max_len, uint8_t index)
{
    if(index >= settings_gps_num) return -1;
    sniprintf(buf, max_len, "%s", settings_gps_items[index]);
    return 0;
}

int _ui_getSettingsGPSValueName(char *buf, uint8_t max_len, uint8_t index)
{
    if(index >= settings_gps_num) return -1;
    switch(index)
    {
        case G_ENABLED:
            sniprintf(buf, max_len, "%s", (last_state.settings.gps_enabled) ?
                                                      currentLanguage->on  :
                                                      currentLanguage->off);
            break;
#ifdef CONFIG_RTC
        case G_SET_TIME:
            sniprintf(buf, max_len, "%s", (last_state.settings.gpsSetTime) ?
                                               currentLanguage->on :
                                               currentLanguage->off);
            break;
        case G_TIMEZONE:
        {
            int8_t tz_hr = (last_state.settings.utc_timezone / 2);
            int8_t tz_mn = (last_state.settings.utc_timezone % 2) * 5;
            char   sign  = ' ';

            if(last_state.settings.utc_timezone > 0)
            {
                sign = '+';
            }
            else if(last_state.settings.utc_timezone < 0)
            {
                sign   = '-';
                tz_hr *= (-1);
                tz_mn *= (-1);
            }

            sniprintf(buf, max_len, "%c%d.%d", sign, tz_hr, tz_mn);
        }
            break;
        case G_TIMEDATE:
            sniprintf(buf, max_len, "Ver");
            break;
#endif
    }
    return 0;
}
#endif

int _ui_getRadioEntryName(char *buf, uint8_t max_len, uint8_t index)
{
    int item = _ui_getRadioItem(last_state.ui_screen, index);
    if(item < 0) return -1;
    sniprintf(buf, max_len, "%s", settings_radio_items[item]);
    return 0;
}

int _ui_getRadioValueName(char *buf, uint8_t max_len, uint8_t row)
{
    int index = _ui_getRadioItem(last_state.ui_screen, row);
    if(index < 0)
        return -1;

    // Only returning the sign
    if(index == R_DIRECTION)
    {
        buf[0] = (last_state.channel.tx_frequency >= last_state.channel.rx_frequency) ? '+' : '-';
        buf[1] = '\0';

        return 0;
    }

    if(index == R_POWER)
    {
        uint32_t mw = last_state.channel.power;
        if (mw < 1000u)
            sniprintf(buf, max_len, "%u mW", (unsigned)mw);
        else if ((mw % 1000u) == 0u)
            sniprintf(buf, max_len, "%u W", (unsigned)(mw / 1000u));
        else
            sniprintf(buf, max_len, "%u.%u W", (unsigned)(mw / 1000u),
                      (unsigned)((mw % 1000u) / 100u));
        return 0;
    }

    if(index == R_DUALWATCH)
    {
        sniprintf(buf, max_len, "%s", last_state.settings.dual_watch
                                      ? currentLanguage->on : currentLanguage->off);
        return 0;
    }

    if(index == R_MICGAIN)
    {
        sniprintf(buf, max_len, "%u dB", (unsigned)last_state.settings.mic_gain);
        return 0;
    }

    if(index == R_SPKGAIN)
    {
        sniprintf(buf, max_len, "%u%%", (unsigned)last_state.settings.spk_gain);
        return 0;
    }

    if(index == R_VOLBAR)
    {
        sniprintf(buf, max_len, "%s", last_state.settings.spk_vol_bar
                                      ? currentLanguage->on : currentLanguage->off);
        return 0;
    }

    if(index == R_RXSAVE)
    {
        static const char *const saveNames[3] = { "No", "1:2", "1:4" };
        uint8_t s = (last_state.settings.rx_save <= 2u) ? last_state.settings.rx_save : 0u;
        sniprintf(buf, max_len, "%s", saveNames[s]);
        return 0;
    }

    if(index == R_TOT)
    {
        static const char *const totNames[6] = { "No", "30 s", "1 min", "2 min", "3 min", "5 min" };
        uint8_t ti = (last_state.settings.tot_idx <= 5u) ? last_state.settings.tot_idx : 4u;
        sniprintf(buf, max_len, "%s", totNames[ti]);
        return 0;
    }

    if(index == R_BCL)
    {
        sniprintf(buf, max_len, "%s", last_state.settings.bcl_en
                                      ? currentLanguage->on : currentLanguage->off);
        return 0;
    }

    if(index == R_BEEP)
    {
        sniprintf(buf, max_len, "%s", last_state.settings.beep_en
                                      ? currentLanguage->on : currentLanguage->off);
        return 0;
    }

    if(index == R_ROGER)
    {
        sniprintf(buf, max_len, "%s", last_state.settings.roger_beep
                                      ? currentLanguage->on : currentLanguage->off);
        return 0;
    }

    if(index == R_AMRX)
    {
        static const char *const amNames[3] = { "Auto", "FM", "AM" };
        uint8_t am = (last_state.settings.am_rx_mode <= 2u) ? last_state.settings.am_rx_mode : 0u;
        sniprintf(buf, max_len, "%s", amNames[am]);
        return 0;
    }

    // Return an x.y string
    uint32_t value  = 0;
    switch(index)
    {
        case R_OFFSET:
        {
            uint32_t txFreq = last_state.channel.tx_frequency;
            uint32_t rxFreq = last_state.channel.rx_frequency;

            // Yes, we're basically reinventing the abs() here. The problem is
            // that abs() works on signed integers and using it would mean
            // casting values back and forth between signed and unsigned.
            if(txFreq > rxFreq)
                value = txFreq - rxFreq;
            else
                value = rxFreq - txFreq;
        }
            break;

        case R_STEP:
            value = freq_steps[last_state.step_index];
            break;
    }

    if((index == R_OFFSET) && (value == 0))
    {
        sniprintf(buf, max_len, "%s", currentLanguage->off);
        return 0;
    }

    uint32_t div    = 1;
    char     prefix = ' ';

    if(value >= 1000000)
    {
        prefix = 'M';
        div    = 1000000;
    }
    else if(value >= 1000)
    {
        prefix = 'k';
        div    = 1000;
    }

    // NOTE: casts are there only to squelch -Wformat warnings on the
    // sniprintf.
    char str[16];
    sniprintf(str, sizeof(str), "%u.%u", (unsigned int)(value / div),
                                        (unsigned int)(value % div));
    stripTrailingZeroes(str);
    sniprintf(buf, max_len, "%s %cHz", str, prefix);

    return 0;
}

#ifdef CONFIG_M17
int _ui_getM17EntryName(char *buf, uint8_t max_len, uint8_t index)
{
    if(index >= settings_m17_num) return -1;
    sniprintf(buf, max_len, "%s", settings_m17_items[index]);
    return 0;
}

int _ui_getM17ValueName(char *buf, uint8_t max_len, uint8_t index)
{
    if(index >= settings_m17_num)
        return -1;

    switch(index)
    {
        case M17_CALLSIGN:
            sniprintf(buf, max_len, "%s", last_state.settings.callsign);
            break;

        case M17_METATEXT:
            // limit display to 8 characters
            if (strlen(last_state.settings.M17_meta_text) > 7)
            {
                char tmp[9];
                memcpy(tmp, last_state.settings.M17_meta_text, 7);
                tmp[8] = 0;
                // append asterisk to indicate more characters than displayed
                sniprintf(buf, max_len, "%s*", tmp);
            }
            else
                sniprintf(buf, max_len, "%s", last_state.settings.M17_meta_text);
        break;

        case M17_CAN:
            sniprintf(buf, max_len, "%d", last_state.settings.m17_can);
            break;
        case M17_CAN_RX:
            sniprintf(buf, max_len, "%s", (last_state.settings.m17_can_rx) ?
                                                           currentLanguage->on :
                                                           currentLanguage->off);
            break;
        case M17_TX_POL:
            sniprintf(buf, max_len, "%s",
                      last_state.settings.m17_tx_pol ? "Invertida" : "Normal");
            break;
        case M17_RX_POL:
        {
            static const char *const polNames[3] = { "Auto", "Normal", "Invertida" };
            uint8_t p = (last_state.settings.m17_polarity <= 2u)
                        ? last_state.settings.m17_polarity : 0u;
            sniprintf(buf, max_len, "%s", polNames[p]);
            break;
        }
        case M17_TX_ENGINE:
            sniprintf(buf, max_len, "%s",
                      last_state.settings.m17_tx_engine ? "4FSK" : "FM-RAM");
            break;
        case M17_RXALL:
            sniprintf(buf, max_len, "%s", (last_state.settings.m17_rx_all) ?
                                                           currentLanguage->on :
                                                           currentLanguage->off);
            break;
        case M17_DEVTRIM:
            sniprintf(buf, max_len, "%+d%%", (int)last_state.settings.m17_dev_trim);
            break;
        case M17_REFLECTOR:
            sniprintf(buf, max_len, "%s", last_state.settings.m17_linked[0]
                                          ? last_state.settings.m17_linked : "Elegir");
            break;
        case M17_TXTEST:
            sniprintf(buf, max_len, "Probar");
            break;
    }

    return 0;
}
#endif

#ifdef CONFIG_DSTAR
int _ui_getDstarEntryName(char *buf, uint8_t max_len, uint8_t index)
{
    if(index >= settings_dstar_num) return -1;
    sniprintf(buf, max_len, "%s", settings_dstar_items[index]);
    return 0;
}

int _ui_getDstarValueName(char *buf, uint8_t max_len, uint8_t index)
{
    if(index >= settings_dstar_num) return -1;
    switch(index)
    {
        case DSTAR_CALLSIGN:
            sniprintf(buf, max_len, "%s", last_state.settings.callsign);
            break;
        case DSTAR_URCALL:
            sniprintf(buf, max_len, "%s", last_state.settings.dstar_urcall[0]
                                          ? last_state.settings.dstar_urcall : "CQCQCQ");
            break;
        case DSTAR_RPT1:
            sniprintf(buf, max_len, "%s", last_state.settings.dstar_rpt1[0]
                                          ? last_state.settings.dstar_rpt1 : "DIRECTO");
            break;
        case DSTAR_RPT2:
            sniprintf(buf, max_len, "%s", last_state.settings.dstar_rpt2[0]
                                          ? last_state.settings.dstar_rpt2 : "DIRECTO");
            break;
        case DSTAR_SUFFIX:
            sniprintf(buf, max_len, "%s", last_state.settings.dstar_suffix);
            break;
        case DSTAR_TXMSG:
            if(strlen(last_state.settings.dstar_msg) > 7)
            {
                char tmp[9];
                memcpy(tmp, last_state.settings.dstar_msg, 7);
                tmp[7] = '\0';
                sniprintf(buf, max_len, "%s*", tmp);
            }
            else
                sniprintf(buf, max_len, "%s", last_state.settings.dstar_msg);
            break;
        case DSTAR_AGC:
            sniprintf(buf, max_len, "%s", last_state.settings.dstar_agc
                                          ? currentLanguage->on : currentLanguage->off);
            break;
        case DSTAR_REFLECTOR:
            sniprintf(buf, max_len, "%s", last_state.settings.dstar_linked[0]
                                          ? last_state.settings.dstar_linked : "Elegir");
            break;
    }
    return 0;
}
#endif

int _ui_getAprsEntryName(char *buf, uint8_t max_len, uint8_t index)
{
    if (index >= settings_aprs_num) return -1;
    sniprintf(buf, max_len, "%s", settings_aprs_items[index]);
    return 0;
}

int _ui_getAprsValueName(char *buf, uint8_t max_len, uint8_t index)
{
    if (index >= settings_aprs_num) return -1;
    static const char *const aprsIntNames[7] = {
        "Manual", "1 min", "2 min", "5 min", "10 min", "15 min", "30 min"
    };
    switch (index) {
        case APRS_EN:
            sniprintf(buf, max_len, "%s", last_state.settings.aprs_en
                                          ? currentLanguage->on : currentLanguage->off);
            break;
        case APRS_FREQ:
            sniprintf(buf, max_len, "%lu.%03lu",
                      (unsigned long)(last_state.settings.aprs_freq / 1000000u),
                      (unsigned long)((last_state.settings.aprs_freq % 1000000u) / 1000u));
            break;
        case APRS_SSID:
            sniprintf(buf, max_len, "-%u", (unsigned)last_state.settings.aprs_ssid);
            break;
        case APRS_INTERVAL: {
            uint8_t iv = (last_state.settings.aprs_interval <= 6u)
                         ? last_state.settings.aprs_interval : 0u;
            sniprintf(buf, max_len, "%s", aprsIntNames[iv]);
            break;
        }
        case APRS_SMART:
            sniprintf(buf, max_len, "%s", last_state.settings.aprs_smart
                                          ? currentLanguage->on : currentLanguage->off);
            break;
        case APRS_TXDELAY:
            sniprintf(buf, max_len, "%u ms", (unsigned)last_state.settings.aprs_tx_delay_ms);
            break;
        case APRS_BEACON:
            sniprintf(buf, max_len, "Enviar");
            break;
    }
    return 0;
}

int _ui_getFMEntryName(char* buf, uint8_t max_len, uint8_t index)
{
    if (index >= settings_fm_num)
        return -1;

    sniprintf(buf, max_len, "%s", settings_fm_items[index]);
    return 0;
}

int _ui_getFMValueName(char* buf, uint8_t max_len, uint8_t index)
{
    if (index >= settings_fm_num)
        return -1;

    switch (index) {
        case CTCSS_Tone: {
            uint16_t tone = ctcss_tone[last_state.channel.fm.txTone];
            sniprintf(buf, max_len, "%d.%d", (tone / 10), (tone % 10));
            break;
        }

        case CTCSS_Enabled:
            sniprintf(buf, max_len, "%s",
                    _ui_getToneEnabledString(last_state.channel.fm.txToneEn,
                                             last_state.channel.fm.rxToneEn,
                                             false));
            break;
    }

    return 0;
}

int _ui_getAccessibilityEntryName(char *buf, uint8_t max_len, uint8_t index)
{
    if(index >= settings_accessibility_num) return -1;
    sniprintf(buf, max_len, "%s", settings_accessibility_items[index]);
    return 0;
}

int _ui_getAccessibilityValueName(char *buf, uint8_t max_len, uint8_t index)
{
    if(index >= settings_accessibility_num) return -1;
    uint8_t value = 0;
    switch(index)
    {
        case A_LEVEL:
        {
            value = last_state.settings.vpLevel;
            switch (value)
            {
                case vpNone:
                    sniprintf(buf, max_len, "%s", currentLanguage->off);
                    break;
                case vpBeep:
                    sniprintf(buf, max_len, "%s", currentLanguage->beep);
                    break;
                default:
                                    sniprintf(buf, max_len, "%d", (value-vpBeep));
                    break;
            }
            break;
        }
        case A_PHONETIC:
            sniprintf(buf, max_len, "%s", last_state.settings.vpPhoneticSpell ? currentLanguage->on : currentLanguage->off);
            break;
        case A_MACRO_LATCH:
            sniprintf(buf, max_len, "%s", last_state.settings.macroMenuLatch ? currentLanguage->on : currentLanguage->off);
            break;
    }
    return 0;
}

int _ui_getBackupRestoreEntryName(char *buf, uint8_t max_len, uint8_t index)
{
    if(index >= backup_restore_num) return -1;
    sniprintf(buf, max_len, "%s", backup_restore_items[index]);
    return 0;
}

int _ui_getInfoEntryName(char *buf, uint8_t max_len, uint8_t index)
{
    if(index >= info_num) return -1;
    sniprintf(buf, max_len, "%s", info_items[index]);
    return 0;
}

int _ui_getInfoValueName(char *buf, uint8_t max_len, uint8_t index)
{
    const hwInfo_t* hwinfo = platform_getHwInfo();
    if(index >= info_num) return -1;
    switch(index)
    {
        case 0: // Git Version
            sniprintf(buf, max_len, "%s", GIT_VERSION);
            break;
        case 1: // Battery voltage
        {
            // Compute integer part and mantissa of voltage value, adding 50mV
            // to mantissa for rounding to nearest integer
            uint16_t volt  = (last_state.v_bat + 50) / 1000;
            uint16_t mvolt = ((last_state.v_bat - volt * 1000) + 50) / 100;
            sniprintf(buf, max_len, "%d.%dV", volt, mvolt);
        }
            break;
        case 2: // Battery charge
            sniprintf(buf, max_len, "%d%%", last_state.charge);
            break;
        case 3: // RSSI
            sniprintf(buf, max_len, "%"PRIi32" dBm", last_state.rssi);
            break;
        case 4: // Heap usage
            sniprintf(buf, max_len, "%dB", getHeapSize() - getCurrentFreeHeap());
            break;
        case 5: // Band
            sniprintf(buf, max_len, "%s %s", hwinfo->vhf_band ? currentLanguage->VHF : "", hwinfo->uhf_band ? currentLanguage->UHF : "");
            break;
        case 6: // VHF
            sniprintf(buf, max_len, "%d - %d", hwinfo->vhf_minFreq, hwinfo->vhf_maxFreq);
            break;
        case 7: // UHF
            sniprintf(buf, max_len, "%d - %d", hwinfo->uhf_minFreq, hwinfo->uhf_maxFreq);
            break;
        case 8: // LCD Type
            sniprintf(buf, max_len, "%d", hwinfo->hw_version);
            break;
        #ifdef PLATFORM_DM32UV
        case 9: // RF variant
            sniprintf(buf, max_len, "%s", radio_dm32uv_isRfB() ? "RF-B" : "RF-A");
            break;
        case 10: // Factory calibration
            sniprintf(buf, max_len, "%s", radio_dm32uv_calSource());
            break;
        case 11: // Raw noise & RSSI
            sniprintf(buf, max_len, "N:%u R:%d",
                      (unsigned)radio_dm32uv_getNoiseRaw(),
                      (int)radio_dm32uv_getRssiRaw());
            break;
        case 12: // ADC ch 0..3 (volume knob probe)
            sniprintf(buf, max_len, "%u/%u/%u/%u",
                      (unsigned)platform_dm32uv_getAdcRaw(0),
                      (unsigned)platform_dm32uv_getAdcRaw(1),
                      (unsigned)platform_dm32uv_getAdcRaw(2),
                      (unsigned)platform_dm32uv_getAdcRaw(3));
            break;
        case 13: // ADC ch 4..7 (volume knob probe)
            sniprintf(buf, max_len, "%u/%u/%u/%u",
                      (unsigned)platform_dm32uv_getAdcRaw(4),
                      (unsigned)platform_dm32uv_getAdcRaw(5),
                      (unsigned)platform_dm32uv_getAdcRaw(6),
                      (unsigned)platform_dm32uv_getAdcRaw(7));
            break;
        case 14: // Calibrated PA DAC drive for current TX freq + power
            sniprintf(buf, max_len, "%u",
                      (unsigned)radio_dm32uv_getPowerDrive(
                          last_state.channel.tx_frequency,
                          last_state.channel.power));
            break;
        #endif
        #ifdef PLATFORM_TTWRPLUS
        case 9: // Radio model
            strncpy(buf, sa8x8_getModel(), max_len);
            break;
        case 10: // Radio firmware version
        {
            // Get FW version string, skip the first nine chars ("sa8x8-fw/")
            uint8_t major, minor, patch, release;
            const char *fwVer = sa8x8_getFwVersion();

            sscanf(fwVer, "sa8x8-fw/v%hhu.%hhu.%hhu.r%hhu", &major, &minor, &patch, &release);
            sniprintf(buf, max_len,"v%hhu.%hhu.%hhu.r%hhu", major, minor, patch, release);
        }
            break;
        #endif
    }
    return 0;
}

int _ui_getBankName(char *buf, uint8_t max_len, uint8_t index)
{
    int result = 0;
    // First bank "All channels" is not read from flash
    if(index == 0)
    {
        strncpy(buf, currentLanguage->allChannels, max_len);
    }
    else
    {
        bankHdr_t bank;
        result = cps_readBankHeader(&bank, index - 1);
        if(result != -1)
            sniprintf(buf, max_len, "%s", bank.name);
    }
    return result;
}

int _ui_getChannelName(char *buf, uint8_t max_len, uint8_t index)
{
    channel_t channel;
    int result = cps_readChannel(&channel, index);
    if(result != -1)
        sniprintf(buf, max_len, "%s", channel.name);
    return result;
}

int _ui_getContactName(char *buf, uint8_t max_len, uint8_t index)
{
    contact_t contact;
    int result = cps_readContact(&contact, index);
    if(result != -1)
        sniprintf(buf, max_len, "%s", contact.name);
    return result;
}

void _ui_drawMenuTop(ui_state_t* ui_state)
{
    gfx_clearScreen();
    // Print "Menu" on top bar
    _ui_drawTitle(currentLanguage->menu);
    // Print menu entries
    _ui_drawMenuList(ui_state->menu_selected, _ui_getMenuTopEntryName);
    _ui_drawMenuFooter();
}

void _ui_drawMenuBank(ui_state_t* ui_state)
{
    gfx_clearScreen();
    // Print "Bank" on top bar
    _ui_drawTitle(currentLanguage->banks);
    // Print bank entries
    _ui_drawMenuList(ui_state->menu_selected, _ui_getBankName);
    _ui_drawMenuFooter();
}

void _ui_drawMenuChannel(ui_state_t* ui_state)
{
    gfx_clearScreen();
    // Print "Channel" on top bar
    _ui_drawTitle(currentLanguage->channels);
    // Print channel entries
    _ui_drawMenuList(ui_state->menu_selected, _ui_getChannelName);
    _ui_drawMenuFooter();
}

void _ui_drawMenuContacts(ui_state_t* ui_state)
{
    gfx_clearScreen();
    // Print "Contacts" on top bar
    _ui_drawTitle(currentLanguage->contacts);
    // Print contact entries
    _ui_drawMenuList(ui_state->menu_selected, _ui_getContactName);
    _ui_drawFooter("", KEY_ICON_BACK "volver");
}

#ifdef CONFIG_GPS
void _ui_drawMenuGPS()
{
    char *fix_buf, *type_buf;
    gfx_clearScreen();
    // Print "GPS" on top bar
    _ui_drawTitle(currentLanguage->gps);
    point_t fix_pos = {layout.line2_pos.x, CONFIG_SCREEN_HEIGHT * 2 / 5};
    // Print GPS status, if no fix, hide details
    if(!last_state.gpsDetected)
        gfx_print(fix_pos, layout.line3_large_font, TEXT_ALIGN_CENTER,
                  color_white, currentLanguage->noGps);
    else if(!last_state.settings.gps_enabled)
        gfx_print(fix_pos, layout.line3_large_font, TEXT_ALIGN_CENTER,
                  color_white, currentLanguage->gpsOff);
    else if (last_state.gps_data.fix_quality == FIX_QUALITY_NO_FIX)
        gfx_print(fix_pos, layout.line3_large_font, TEXT_ALIGN_CENTER,
                  color_white, currentLanguage->noFix);
    else if (last_state.gps_data.fix_quality == FIX_QUALITY_ESTIMATED)
        gfx_print(fix_pos, layout.line3_large_font, TEXT_ALIGN_CENTER,
                  color_white, currentLanguage->fixLost);
    else
    {
        switch(last_state.gps_data.fix_quality)
        {
            case FIX_QUALITY_GPS:
                fix_buf = "GPS";
                break;
            case FIX_QUALITY_DGPS:
                fix_buf = "DGPS";
                break;
            case FIX_QUALITY_PPS:
                fix_buf = "PPS";
                break;
            case FIX_QUALITY_RTK:
            case FIX_QUALITY_RTK_FLOAT:
                fix_buf = "RTK";
                break;
            default:
                fix_buf = (char*)currentLanguage->error;
                break;
        }

        switch(last_state.gps_data.fix_type)
        {
            case FIX_TYPE_NOT_AVAIL:
                type_buf = "";
                break;
            case FIX_TYPE_2D:
                type_buf = "2D";
                break;
            case FIX_TYPE_3D:
                type_buf = "3D";
                break;
            default:
                type_buf = (char*)currentLanguage->error;
                break;
        }
        gfx_print(layout.line1_pos, layout.top_font, TEXT_ALIGN_LEFT,
                  color_white, fix_buf);

        // Convert from signed longitude, to unsigned + direction
        int32_t latitude     = abs(last_state.gps_data.latitude);
        uint8_t latitude_int = latitude / 1000000;
        int32_t latitude_dec = latitude % 1000000;
        char *direction_lat  = (last_state.gps_data.latitude < 0) ? "S     " : "N     ";

        gfx_print(layout.line1_pos, layout.top_font, TEXT_ALIGN_CENTER,
                  color_white, direction_lat);
        gfx_print(layout.line1_pos, layout.top_font, TEXT_ALIGN_RIGHT,
                  color_white, "%d.%.6d", latitude_int, latitude_dec);
        gfx_print(layout.line2_pos, layout.top_font, TEXT_ALIGN_LEFT,
                  color_white, type_buf);

        // Convert from signed longitude, to unsigned + direction
        int32_t longitude     = abs(last_state.gps_data.longitude);
        uint8_t longitude_int = longitude / 1000000;
        int32_t longitude_dec = longitude % 1000000;
        char *direction_lon   = (last_state.gps_data.longitude < 0) ? "W     " : "E     ";

        gfx_print(layout.line2_pos, layout.top_font, TEXT_ALIGN_CENTER,
                  color_white, direction_lon);
        gfx_print(layout.line2_pos, layout.top_font, TEXT_ALIGN_RIGHT,
                  color_white, "%d.%.6d", longitude_int, longitude_dec);
        char grid[7];
        aprs_latLonToMaidenhead(last_state.gps_data.latitude,
                                last_state.gps_data.longitude, grid);
        gfx_print(layout.bottom_pos, layout.bottom_font, TEXT_ALIGN_CENTER,
                  color_white, "%s  %dkm/h  %dm",
                  grid,
                  last_state.gps_data.speed,
                  last_state.gps_data.altitude);
    }
    // Draw compass
    point_t compass_pos = {layout.horizontal_pad * 2, CONFIG_SCREEN_HEIGHT / 2};
    gfx_drawGPScompass(compass_pos,
                       CONFIG_SCREEN_WIDTH / 9 + 2,
                       last_state.gps_data.tmg_true,
                       last_state.gps_data.fix_quality != 0 &&
                       last_state.gps_data.fix_quality != 6);
    // Draw satellites bar graph
    point_t bar_pos = {layout.line3_large_pos.x + CONFIG_SCREEN_WIDTH * 1 / 3, CONFIG_SCREEN_HEIGHT / 2};
    gfx_drawGPSgraph(bar_pos,
                     (CONFIG_SCREEN_WIDTH * 2 / 3) - layout.horizontal_pad,
                     CONFIG_SCREEN_HEIGHT / 3,
                     last_state.gps_data.satellites,
                     last_state.gps_data.active_sats);
    _ui_drawFooter("", KEY_ICON_BACK "volver");
}
#endif

void _ui_drawMenuSettings(ui_state_t* ui_state)
{
    gfx_clearScreen();
    // Print "Settings" on top bar
    _ui_drawTitle(currentLanguage->settings);
    // Print menu entries
    _ui_drawMenuList(ui_state->menu_selected, _ui_getSettingsEntryName);
    _ui_drawMenuFooter();
}

void _ui_drawMenuBackupRestore(ui_state_t* ui_state)
{
    gfx_clearScreen();
    // Print "Backup & Restore" on top bar
    _ui_drawTitle(currentLanguage->backupAndRestore);
    // Print menu entries
    _ui_drawMenuList(ui_state->menu_selected, _ui_getBackupRestoreEntryName);
}

void _ui_drawMenuBackup(ui_state_t* ui_state)
{
    (void) ui_state;

    gfx_clearScreen();
    // Print "Flash Backup" on top bar
    _ui_drawTitle(currentLanguage->flashBackup);
    // Print backup message
    point_t line = layout.line2_pos;
    gfx_print(line, FONT_SIZE_8PT, TEXT_ALIGN_CENTER,
              color_white, currentLanguage->connectToRTXTool);
    line.y += 18;
    gfx_print(line, FONT_SIZE_8PT, TEXT_ALIGN_CENTER,
              color_white, currentLanguage->toBackupFlashAnd);
    line.y += 18;
    gfx_print(line, FONT_SIZE_8PT, TEXT_ALIGN_CENTER,
              color_white, currentLanguage->pressPTTToStart);

   if (!platform_getPttStatus())
        return;

    state.devStatus     = DATATRANSFER;
    state.backup_eflash = true;
}

void _ui_drawMenuRestore(ui_state_t* ui_state)
{
    (void) ui_state;

    gfx_clearScreen();
    // Print "Flash Restore" on top bar
    _ui_drawTitle(currentLanguage->flashRestore);
    // Print backup message
    point_t line = layout.line2_pos;
    gfx_print(line, FONT_SIZE_8PT, TEXT_ALIGN_CENTER,
              color_white, currentLanguage->connectToRTXTool);
    line.y += 18;
    gfx_print(line, FONT_SIZE_8PT, TEXT_ALIGN_CENTER,
              color_white, currentLanguage->toRestoreFlashAnd);
    line.y += 18;
    gfx_print(line, FONT_SIZE_8PT, TEXT_ALIGN_CENTER,
              color_white, currentLanguage->pressPTTToStart);

    if (!platform_getPttStatus())
        return;

    state.devStatus      = DATATRANSFER;
    state.restore_eflash = true;
}

void _ui_drawMenuInfo(ui_state_t* ui_state)
{
    gfx_clearScreen();
    // Print "Info" on top bar
    _ui_drawTitle(currentLanguage->info);
    // Print menu entries
    _ui_drawMenuListValue(ui_state, ui_state->menu_selected, _ui_getInfoEntryName,
                           _ui_getInfoValueName);
    _ui_drawFooter(KEY_ICON_MENU "créditos", KEY_ICON_BACK "volver");
}

void _ui_drawMenuAbout(ui_state_t* ui_state)
{
    gfx_clearScreen();

#if CONFIG_SCREEN_HEIGHT >= 300
    // Everything fits: the author of this fork, then the OpenRTX team
    (void) ui_state;
    _ui_drawTitle(currentLanguage->about);
    gfx_print((point_t) { 0, 58 }, FONT_SIZE_10PT, TEXT_ALIGN_CENTER, color_white,
              "OpenRTX DM-32UV");
    gfx_print((point_t) { 0, 80 }, FONT_SIZE_8PT, TEXT_ALIGN_CENTER, color_soft,
              "Creador de este fork");
    gfx_print((point_t) { 0, 102 }, FONT_SIZE_10PT, TEXT_ALIGN_CENTER, yellow_fab413,
              "Santiago Vahnovan");
    gfx_print((point_t) { 0, 125 }, FONT_SIZE_12PT, TEXT_ALIGN_CENTER, yellow_fab413,
              "LW1EXU");
    gfx_drawHLine(136, 1, color_grey);
    gfx_print((point_t) { 0, 154 }, FONT_SIZE_8PT, TEXT_ALIGN_CENTER, color_soft,
              "Equipo de OpenRTX");
    point_t line = { 0, 174 };
    for (uint8_t i = 1; i < author_num; i++)
    {
        gfx_print(line, FONT_SIZE_8PT, TEXT_ALIGN_CENTER, color_white, "%s", authors[i]);
        line.y += 18;
    }
    _ui_drawFooter("", KEY_ICON_BACK "volver");
#else

    point_t logo_pos;
    if(CONFIG_SCREEN_HEIGHT >= 100)
    {
        logo_pos.x = 0;
        logo_pos.y = CONFIG_SCREEN_HEIGHT / 5;
        gfx_print(logo_pos, FONT_SIZE_12PT, TEXT_ALIGN_CENTER, yellow_fab413,
                  "O P N\nR T X");
    }
    else
    {
        logo_pos.x = layout.horizontal_pad;
        logo_pos.y = layout.line3_large_h;
        gfx_print(logo_pos, layout.line3_large_font, TEXT_ALIGN_CENTER,
                  yellow_fab413, currentLanguage->openRTX);
    }

    point_t pos = {CONFIG_SCREEN_WIDTH / 7, CONFIG_SCREEN_HEIGHT - (layout.menu_h * 3) - 5};
    uint8_t entries_in_screen = (CONFIG_SCREEN_HEIGHT - 1 - pos.y) / layout.menu_h + 1;
    uint8_t max_scroll = author_num - entries_in_screen;

    if(ui_state->menu_selected >= max_scroll)
        ui_state->menu_selected = max_scroll;

    for(uint8_t item = 0; item < entries_in_screen; item++)
    {
        uint8_t elem = ui_state->menu_selected + item;
        gfx_print(pos, layout.menu_font, TEXT_ALIGN_LEFT, color_white, authors[elem]);
        pos.y += layout.menu_h;
    }
#endif
}

void _ui_drawSettingsDisplay(ui_state_t* ui_state)
{
    gfx_clearScreen();
    // Print "Display" on top bar
    _ui_drawTitle(currentLanguage->display);
    // Print display settings entries
    _ui_drawMenuListValue(ui_state, ui_state->menu_selected, _ui_getDisplayEntryName,
                           _ui_getDisplayValueName);
    _ui_drawValuesFooter(ui_state);
}

#ifdef CONFIG_GPS
void _ui_drawSettingsGPS(ui_state_t* ui_state)
{
    gfx_clearScreen();
    // Print "GPS Settings" on top bar
    _ui_drawTitle(currentLanguage->gpsSettings);
    // Print display settings entries
    _ui_drawMenuListValue(ui_state, ui_state->menu_selected,
                          _ui_getSettingsGPSEntryName,
                          _ui_getSettingsGPSValueName);
    _ui_drawValuesFooter(ui_state);
}
#endif

#ifdef CONFIG_RTC
void _ui_drawSettingsTimeDate()
{
    gfx_clearScreen();
    datetime_t local_time = utcToLocalTime(last_state.time,
                                           last_state.settings.utc_timezone);
    // Print "Time&Date" on top bar
    _ui_drawTitle(currentLanguage->timeAndDate);
    // Print current time and date
    gfx_print(layout.line2_pos, layout.input_font, TEXT_ALIGN_CENTER,
              color_white, "%02d/%02d/%02d",
              local_time.date, local_time.month, local_time.year);
    gfx_print(layout.line3_large_pos, layout.input_font, TEXT_ALIGN_CENTER,
              color_white, "%02d:%02d:%02d",
              local_time.hour, local_time.minute, local_time.second);
    _ui_drawFooter(KEY_ICON_MENU "cambiar", KEY_ICON_BACK "volver");
}

void _ui_drawSettingsTimeDateSet(ui_state_t* ui_state)
{
    (void) last_state;

    gfx_clearScreen();
    // Print "Time&Date" on top bar
    _ui_drawTitle(currentLanguage->timeAndDate);
    if(ui_state->input_position <= 0)
    {
        strcpy(ui_state->new_date_buf, "__/__/__");
        strcpy(ui_state->new_time_buf, "__:__:00");
    }
    else
    {
        char input_char = ui_state->input_number + '0';
        // Insert date digit
        if(ui_state->input_position <= 6)
        {
            uint8_t pos = ui_state->input_position -1;
            // Skip "/"
            if(ui_state->input_position > 2) pos += 1;
            if(ui_state->input_position > 4) pos += 1;
            ui_state->new_date_buf[pos] = input_char;
        }
        // Insert time digit
        else
        {
            uint8_t pos = ui_state->input_position -7;
            // Skip ":"
            if(ui_state->input_position > 8) pos += 1;
            ui_state->new_time_buf[pos] = input_char;
        }
    }
    gfx_print(layout.line2_pos, layout.input_font, TEXT_ALIGN_CENTER,
              color_white, ui_state->new_date_buf);
    gfx_print(layout.line3_large_pos, layout.input_font, TEXT_ALIGN_CENTER,
              color_white, ui_state->new_time_buf);
    _ui_drawFooter(KEY_ICON_MENU "guardar", KEY_ICON_BACK "cancelar");
}
#endif

#ifdef CONFIG_M17
void _ui_drawSettingsM17(ui_state_t* ui_state)
{
    gfx_clearScreen();
    // Print "M17 Settings" on top bar
    _ui_drawTitle(currentLanguage->m17settings);
    if((ui_state->edit_mode) && (ui_state->menu_selected == M17_CALLSIGN))
    {
        uint16_t rect_width = CONFIG_SCREEN_WIDTH - (layout.horizontal_pad * 2);
        uint16_t rect_height = (CONFIG_SCREEN_HEIGHT - (layout.top_h + layout.bottom_h))/2;
        point_t rect_origin = {(CONFIG_SCREEN_WIDTH - rect_width) / 2,
                               (CONFIG_SCREEN_HEIGHT - rect_height) / 2};

        gfx_printLine(1, 4, layout.top_h, CONFIG_SCREEN_HEIGHT - layout.bottom_h,
                    layout.horizontal_pad, layout.menu_font,
                    TEXT_ALIGN_LEFT, color_white, currentLanguage->callsign);
        gfx_drawRect(rect_origin, rect_width, rect_height, color_white, false);
        // Print M17 callsign being typed
        gfx_printLine(1, 1, layout.top_h, CONFIG_SCREEN_HEIGHT - layout.bottom_h,
                      layout.horizontal_pad, layout.input_font,
                      TEXT_ALIGN_CENTER, color_white, ui_state->new_callsign);
    }
    else
    if((ui_state->edit_message) && (ui_state->menu_selected == M17_METATEXT))
    {
        uint16_t rect_width = CONFIG_SCREEN_WIDTH - (layout.horizontal_pad * 2);
        uint16_t rect_height = (CONFIG_SCREEN_HEIGHT - (layout.top_h + layout.bottom_h))/2;
        point_t rect_origin = {(CONFIG_SCREEN_WIDTH - rect_width) / 2,
            (CONFIG_SCREEN_HEIGHT - rect_height) / 2};

        gfx_printLine(1, 4, layout.top_h, CONFIG_SCREEN_HEIGHT - layout.bottom_h,
                    layout.horizontal_pad, layout.menu_font,
                    TEXT_ALIGN_LEFT, color_white, currentLanguage->metaText);
        gfx_drawRect(rect_origin, rect_width, rect_height, color_white, false);
        // Print M17 message being typed
        gfx_printLine(1, 1, layout.top_h, CONFIG_SCREEN_HEIGHT - layout.bottom_h,
                        layout.horizontal_pad, layout.message_font,
                        TEXT_ALIGN_CENTER, color_white, ui_state->new_message);
    }
    else
    {
        _ui_drawMenuListValue(ui_state, ui_state->menu_selected, _ui_getM17EntryName,
                              _ui_getM17ValueName);
        _ui_drawValuesFooter(ui_state);
    }
}
#endif

#ifdef CONFIG_DSTAR
void _ui_drawSettingsDstar(ui_state_t* ui_state)
{
    gfx_clearScreen();
    _ui_drawTitle("D-Star");
    if(ui_state->edit_mode)
    {
        uint16_t rect_width = CONFIG_SCREEN_WIDTH - (layout.horizontal_pad * 2);
        uint16_t rect_height = (CONFIG_SCREEN_HEIGHT - (layout.top_h + layout.bottom_h)) / 2;
        point_t rect_origin = {(CONFIG_SCREEN_WIDTH - rect_width) / 2,
                               (CONFIG_SCREEN_HEIGHT - rect_height) / 2};

        gfx_printLine(1, 4, layout.top_h, CONFIG_SCREEN_HEIGHT - layout.bottom_h,
                      layout.horizontal_pad, layout.menu_font,
                      TEXT_ALIGN_LEFT, color_white,
                      settings_dstar_items[ui_state->menu_selected]);
        gfx_drawRect(rect_origin, rect_width, rect_height, color_white, false);
        if(ui_state->edit_message)
        {
            gfx_printLine(1, 1, layout.top_h, CONFIG_SCREEN_HEIGHT - layout.bottom_h,
                          layout.horizontal_pad, layout.message_font,
                          TEXT_ALIGN_CENTER, color_white, ui_state->new_message);
        }
        else
        {
            gfx_printLine(1, 1, layout.top_h, CONFIG_SCREEN_HEIGHT - layout.bottom_h,
                          layout.horizontal_pad, layout.input_font,
                          TEXT_ALIGN_CENTER, color_white, ui_state->new_callsign);
        }
    }
    else
    {
        _ui_drawMenuListValue(ui_state, ui_state->menu_selected, _ui_getDstarEntryName,
                              _ui_getDstarValueName);
        _ui_drawFooter(KEY_ICON_MENU "cambiar", KEY_ICON_BACK "volver");
    }
}
#endif

void _ui_drawSettingsFM(ui_state_t* ui_state)
{
    gfx_clearScreen();
    // Print "FM Settings" on top bar
    _ui_drawTitle(currentLanguage->fm);
    // Print FM settings entries
    _ui_drawMenuListValue(ui_state, ui_state->menu_selected, _ui_getFMEntryName,
                          _ui_getFMValueName);
    _ui_drawValuesFooter(ui_state);
}

void _ui_drawSettingsAprs(ui_state_t* ui_state)
{
    gfx_clearScreen();
    _ui_drawTitle("APRS");
    _ui_drawMenuListValue(ui_state, ui_state->menu_selected,
                          _ui_getAprsEntryName, _ui_getAprsValueName);
    _ui_drawValuesFooter(ui_state);
}

static void _ui_formatAge(char *buf, size_t maxLen, long long rxTickMs)
{
    long long dtMs = getTick() - rxTickMs;
    if (dtMs < 0) dtMs = 0;
    unsigned long sec = (unsigned long)(dtMs / 1000ll);
    if (sec < 60u)
        sniprintf(buf, maxLen, "%lu s", sec);
    else if (sec < 3600u)
        sniprintf(buf, maxLen, "%lu min", sec / 60u);
    else
        sniprintf(buf, maxLen, "%lu h", sec / 3600u);
}

static bool _ui_hasGpsFix(void)
{
#ifdef CONFIG_GPS
    return (last_state.gps_data.fix_quality > 0 && last_state.gps_data.fix_quality != 6);
#else
    return false;
#endif
}

static int _ui_getAprsHeardEntryName(char *buf, uint8_t max_len, uint8_t index)
{
    aprsRxEntry_t e;
    if (!aprs_rxLogGet(index, &e))
        return -1;
    sniprintf(buf, max_len, "%s", e.src);
    return 0;
}

static int _ui_getAprsHeardValueName(char *buf, uint8_t max_len, uint8_t index)
{
    aprsRxEntry_t e;
    if (!aprs_rxLogGet(index, &e))
        return -1;
#ifdef CONFIG_GPS
    if (e.hasPos && _ui_hasGpsFix()) {
        uint32_t distTenth = 0;
        uint16_t bearing = 0;
        aprs_calcDistBearing(last_state.gps_data.latitude,
                             last_state.gps_data.longitude,
                             e.latMicroDeg, e.lonMicroDeg,
                             &distTenth, &bearing);
        sniprintf(buf, max_len, "%lu.%lu km %s",
                  (unsigned long)(distTenth / 10u),
                  (unsigned long)(distTenth % 10u),
                  aprs_bearingToCompass(bearing));
        return 0;
    }
#endif
    _ui_formatAge(buf, max_len, e.rxTickMs);
    return 0;
}

void _ui_drawMenuAprs(ui_state_t *ui_state)
{
    gfx_clearScreen();
    size_t cnt = aprs_rxLogCount();
    if (cnt > 0u) {
        char title[24];
        sniprintf(title, sizeof(title), "APRS, %u", (unsigned)cnt);
        _ui_drawTitle(title);
        if (ui_state->menu_selected >= cnt)
            ui_state->menu_selected = (uint8_t)(cnt - 1u);
        _ui_drawMenuListValue(ui_state, ui_state->menu_selected,
                              _ui_getAprsHeardEntryName,
                              _ui_getAprsHeardValueName);
        _ui_drawFooter(KEY_ICON_MENU "ver", "*: borrar");
    } else {
        _ui_drawTitle("APRS");
        gfx_print(layout.line2_pos, layout.menu_font, TEXT_ALIGN_CENTER,
                  color_white, "Sin paquetes");
        gfx_print(layout.line3_large_pos, FONT_SIZE_8PT, TEXT_ALIGN_CENTER,
                  yellow_fab413,
                  last_state.settings.aprs_en ? "Escuchando" : "Activalo en Ajustes, Modos");
#if CONFIG_SCREEN_HEIGHT >= 300
        if (last_state.settings.aprs_en) {
            uint32_t halves = 0, flags = 0, crcErr = 0;
            uint16_t afLvl = 0;
            aprs_rxStatsGet(&halves, &flags, &crcErr, &afLvl);
            point_t statPos = { 0, (int16_t)(CONFIG_SCREEN_HEIGHT - 16) };
            gfx_print(statPos, FONT_SIZE_8PT, TEXT_ALIGN_CENTER, color_grey,
                      "AF:%lu L:%u F:%lu E:%lu",
                      (unsigned long)halves, (unsigned)afLvl,
                      (unsigned long)flags, (unsigned long)crcErr);
        }
#endif
    }
}

void _ui_drawMenuAprsDetail(ui_state_t *ui_state)
{
    gfx_clearScreen();
    aprsRxEntry_t e;
    if (!aprs_rxLogGet(ui_state->aprs_selected, &e)) {
        _ui_drawTitle("APRS");
        gfx_print(layout.line2_pos, layout.menu_font, TEXT_ALIGN_CENTER,
                  color_white, "Sin paquete");
        return;
    }

    _ui_drawTitle(e.src);

    char ageBuf[12];
    _ui_formatAge(ageBuf, sizeof(ageBuf), e.rxTickMs);

    int16_t y = layout.line1_pos.y;
    const int16_t step = (CONFIG_SCREEN_HEIGHT >= 300) ? 22 : 13;
    const fontSize_t f = (CONFIG_SCREEN_HEIGHT >= 300) ? FONT_SIZE_8PT : FONT_SIZE_6PT;
    const color_t dim = { 170, 170, 170, 255 };

    gfx_print((point_t){ layout.horizontal_pad, y }, f, TEXT_ALIGN_LEFT,
              color_white, "Para %s, hace %s", e.dst, ageBuf);
    y += step;

    if (e.path[0] != '\0') {
        gfx_print((point_t){ layout.horizontal_pad, y }, f, TEXT_ALIGN_LEFT,
                  dim, "Vía %.22s", e.path);
        y += step;
    }

    if (e.hasPos) {
        int32_t latAbs = (e.latMicroDeg < 0) ? -e.latMicroDeg : e.latMicroDeg;
        int32_t lonAbs = (e.lonMicroDeg < 0) ? -e.lonMicroDeg : e.lonMicroDeg;
        gfx_print((point_t){ layout.horizontal_pad, y }, f, TEXT_ALIGN_LEFT,
                  color_white, "%c%ld.%04ld %c%ld.%04ld",
                  (e.latMicroDeg < 0) ? '-' : '+',
                  (long)(latAbs / 1000000), (long)((latAbs % 1000000) / 100),
                  (e.lonMicroDeg < 0) ? '-' : '+',
                  (long)(lonAbs / 1000000), (long)((lonAbs % 1000000) / 100));
        y += step;

#ifdef CONFIG_GPS
        if (_ui_hasGpsFix()) {
            uint32_t distTenth = 0;
            uint16_t bearing = 0;
            aprs_calcDistBearing(last_state.gps_data.latitude,
                                 last_state.gps_data.longitude,
                                 e.latMicroDeg, e.lonMicroDeg,
                                 &distTenth, &bearing);
            gfx_print((point_t){ layout.horizontal_pad, y }, f, TEXT_ALIGN_LEFT,
                      yellow_fab413, "A %lu.%lu km  %s (%03u°)",
                      (unsigned long)(distTenth / 10u),
                      (unsigned long)(distTenth % 10u),
                      aprs_bearingToCompass(bearing),
                      (unsigned)bearing);
            y += step;
        }
#endif
    }

    const char *msg = (e.comment[0] != '\0') ? e.comment : e.info;
    size_t mlen = strlen(msg);
    const size_t charsPerLine = (CONFIG_SCREEN_HEIGHT >= 300) ? 26u : 20u;
    size_t off = 0;
    y += 4;
    while (off < mlen && y < (CONFIG_SCREEN_HEIGHT - 24)) {
        char line[32];
        size_t chunk = mlen - off;
        if (chunk > charsPerLine) chunk = charsPerLine;
        memcpy(line, msg + off, chunk);
        line[chunk] = '\0';
        gfx_print((point_t){ layout.horizontal_pad, y }, f, TEXT_ALIGN_LEFT,
                  color_white, "%s", line);
        off += chunk;
        y += step;
    }

    _ui_drawFooter("", KEY_ICON_BACK "volver");
}

static ui_state_t *reflDrawState = NULL;

static int _ui_getReflectorEntryName(char *buf, uint8_t max_len, uint8_t index)
{
    if (index >= menu_reflector_num) return -1;
    sniprintf(buf, max_len, "%s", menu_reflector_items[index]);
    return 0;
}

static int _ui_getReflectorValueName(char *buf, uint8_t max_len, uint8_t index)
{
    if (index >= menu_reflector_num || reflDrawState == NULL) return -1;
    ui_state_t *u = reflDrawState;
    switch (index) {
        case REFL_ITEM_ACTION:
            sniprintf(buf, max_len, "%s", refl_getActionName((reflAction_t)u->refl_action));
            break;
        case REFL_ITEM_PRESET: {
            const reflPreset_t *p = u->refl_is_dstar
                ? refl_getDstarPreset(u->refl_preset)
                : refl_getM17Preset(u->refl_preset);
            sniprintf(buf, max_len, "%s", p ? p->label : "-");
            break;
        }
        case REFL_ITEM_PREFIX:
            if (u->refl_is_dstar)
                sniprintf(buf, max_len, "%s", refl_getDstarPrefixName((dstarPrefix_t)u->refl_prefix));
            else
                sniprintf(buf, max_len, "M17-%s", u->refl_code);
            break;
        case REFL_ITEM_NUMBER:
            if (u->refl_is_dstar)
                sniprintf(buf, max_len, "%03u", (unsigned)u->refl_num);
            else
                sniprintf(buf, max_len, "---");
            break;
        case REFL_ITEM_MODULE:
            sniprintf(buf, max_len, "%c", u->refl_mod);
            break;
        case REFL_ITEM_APPLY: {
            char cmd[10] = {0};
            if (u->refl_is_dstar) {
                refl_formatDstarUrcall(cmd, (dstarPrefix_t)u->refl_prefix,
                                       u->refl_num, u->refl_mod,
                                       (reflAction_t)u->refl_action);
            } else {
                refl_formatM17Dest(cmd, u->refl_code, u->refl_mod,
                                   (reflAction_t)u->refl_action);
                if (cmd[0] == '\0') strcpy(cmd, "ALL");
            }
            sniprintf(buf, max_len, "%s", cmd);
            break;
        }
    }
    return 0;
}

void _ui_drawMenuReflector(ui_state_t* ui_state)
{
    gfx_clearScreen();
    _ui_drawTitle(ui_state->refl_is_dstar ? "Reflector D-Star" : "Reflector M17");
    reflDrawState = ui_state;
    _ui_drawMenuListValue(ui_state, ui_state->menu_selected,
                          _ui_getReflectorEntryName,
                          _ui_getReflectorValueName);
    if (ui_state->menu_selected == REFL_ITEM_APPLY)
        _ui_drawFooter(KEY_ICON_MENU "aplicar", KEY_ICON_BACK "volver");
    else
        _ui_drawValuesFooter(ui_state);
}

void _ui_drawSettingsAccessibility(ui_state_t* ui_state)
{
    gfx_clearScreen();
    // Print "Accessibility" on top bar
    _ui_drawTitle(currentLanguage->accessibility);
    // Print accessibility settings entries
    _ui_drawMenuListValue(ui_state, ui_state->menu_selected, _ui_getAccessibilityEntryName,
                           _ui_getAccessibilityValueName);
    _ui_drawValuesFooter(ui_state);
}

void _ui_drawSettingsReset2Defaults(ui_state_t* ui_state)
{
    (void) ui_state;

    static int drawcnt = 0;
    static long long lastDraw = 0;

    gfx_clearScreen();
    _ui_drawTitle(currentLanguage->resetToDefaults);

    // Make text flash yellow once every 1s
    color_t textcolor = drawcnt % 2 == 0 ? color_white : yellow_fab413;
    gfx_printLine(1, 4, layout.top_h, CONFIG_SCREEN_HEIGHT - layout.bottom_h,
                  layout.horizontal_pad, layout.top_font,
                  TEXT_ALIGN_CENTER, textcolor, currentLanguage->toReset);
    gfx_printLine(2, 4, layout.top_h, CONFIG_SCREEN_HEIGHT - layout.bottom_h,
                  layout.horizontal_pad, layout.top_font,
                  TEXT_ALIGN_CENTER, textcolor, currentLanguage->pressEnterTwice);

    if((getTick() - lastDraw) > 1000)
    {
        drawcnt++;
        lastDraw = getTick();
    }

    drawcnt++;
    _ui_drawFooter(KEY_ICON_MENU "aceptar", KEY_ICON_BACK "volver");
}

void _ui_drawSettingsModes(ui_state_t* ui_state)
{
    gfx_clearScreen();
    _ui_drawTitle("Modos");
    _ui_drawMenuList(ui_state->menu_selected, _ui_getModesEntryName);
    _ui_drawMenuFooter();
}

void _ui_drawSettingsSystem(ui_state_t* ui_state)
{
    gfx_clearScreen();
    _ui_drawTitle("Sistema");
    _ui_drawMenuList(ui_state->menu_selected, _ui_getSystemEntryName);
    _ui_drawMenuFooter();
}

#if CONFIG_SCREEN_HEIGHT >= 300
/*
 * Two lines on what a radio setting does, below the list
 */
static void _ui_drawRadioHelp(int item)
{
    static const char *const help[][2] =
    {
        [R_OFFSET]    = { "Diferencia entre la", "frecuencia de RX y la de TX." },
        [R_DIRECTION] = { "Si transmite por encima o", "por debajo de la de RX." },
        [R_STEP]      = { "Cuánto cambia la frecuencia", "con cada paso de la perilla." },
        [R_POWER]     = { "Más potencia llega más", "lejos y gasta más batería." },
        [R_DUALWATCH] = { "Escucha los dos VFO,", "un rato cada uno." },
        [R_MICGAIN]   = { "Más alto se oye más fuerte,", "pero puede saturar." },
        [R_SPKGAIN]   = { "Volumen de la voz digital,", "además de la perilla." },
        [R_VOLBAR]    = { "Muestra el volumen sobre", "la barra de señal." },
        [R_RXSAVE]    = { "Apaga el receptor de a ratos", "para cuidar la batería." },
        [R_TOT]       = { "Corta la transmisión si se", "pasa de este tiempo." },
        [R_BCL]       = { "No transmite si hay alguien", "hablando en el canal." },
        [R_BEEP]      = { "Suena al apretar una", "tecla." },
        [R_ROGER]     = { "Avisa a los demás que", "soltaste el PTT." },
        [R_AMRX]      = { "En automático usa AM entre", "108 y 136 MHz." },
    };

    if ((item < 0) || (item >= (int)(sizeof(help) / sizeof(help[0]))))
        return;

    const point_t card = { layout.horizontal_pad, 232 };
    gfx_drawRect(card, CONFIG_SCREEN_WIDTH - 2 * layout.horizontal_pad, 52,
                 color_card, true);
    gfx_print((point_t){ 18, 253 }, FONT_SIZE_8PT, TEXT_ALIGN_LEFT, color_soft,
              "%s", help[item][0]);
    gfx_print((point_t){ 18, 273 }, FONT_SIZE_8PT, TEXT_ALIGN_LEFT, color_soft,
              "%s", help[item][1]);
}
#endif

void _ui_drawSettingsRadio(ui_state_t* ui_state)
{
    gfx_clearScreen();

    int item = _ui_getRadioItem(last_state.ui_screen, ui_state->menu_selected);

    if (last_state.ui_screen == SETTINGS_TX)
        _ui_drawTitle("Transmisión");
    else if (last_state.ui_screen == SETTINGS_AUDIO)
        _ui_drawTitle("Audio");
    else
        _ui_drawTitle("Radio");


    // Handle the special case where a frequency is being input
    if ((item == R_OFFSET) && (ui_state->edit_mode))
    {
        char buf[17] = { 0 };
        uint16_t rect_width = CONFIG_SCREEN_WIDTH - (layout.horizontal_pad * 2);
        uint16_t rect_height = (CONFIG_SCREEN_HEIGHT - (layout.top_h + layout.bottom_h))/2;
        point_t rect_origin = {(CONFIG_SCREEN_WIDTH - rect_width) / 2,
                               (CONFIG_SCREEN_HEIGHT - rect_height) / 2};

        gfx_drawRect(rect_origin, rect_width, rect_height, color_white, false);

        // Print frequency with the most sensible unit
        char     prefix = ' ';
        uint32_t div    = 1;
        if(ui_state->new_offset >= 1000000)
        {
            prefix = 'M';
            div    = 1000000;
        }
        else if(ui_state->new_offset >= 1000)
        {
            prefix = 'k';
            div    = 1000;
        }

        // NOTE: casts are there only to squelch -Wformat warnings on the
        // sniprintf.
        sniprintf(buf, sizeof(buf), "%u.%u", (unsigned int)(ui_state->new_offset / div),
                                            (unsigned int)(ui_state->new_offset % div));
        stripTrailingZeroes(buf);

        gfx_printLine(1, 1, layout.top_h, CONFIG_SCREEN_HEIGHT - layout.bottom_h,
                      layout.horizontal_pad, layout.input_font,
                      TEXT_ALIGN_CENTER, color_white, "%s%cHz", buf, prefix);
    }
    else
    {
        // Print radio settings entries
        _ui_drawMenuListValue(ui_state, ui_state->menu_selected, _ui_getRadioEntryName,
                               _ui_getRadioValueName);
#if CONFIG_SCREEN_HEIGHT >= 300
        _ui_drawRadioHelp(item);
#endif
        _ui_drawValuesFooter(ui_state);
    }
}

#if CONFIG_SCREEN_HEIGHT < 300
static void _ui_drawMacroTop()
{
    _ui_drawTitle(currentLanguage->macroMenu);
    if (macro_latched)
    {
        gfx_drawSymbol(layout.top_pos, layout.top_symbol_size, TEXT_ALIGN_LEFT,
                       color_white, SYMBOL_ALPHA_M_BOX_OUTLINE);
    }
    if(last_state.settings.gps_enabled)
    {
        if(last_state.gps_data.fix_quality > 0)
        {
            gfx_drawSymbol(layout.top_pos, layout.top_symbol_size, TEXT_ALIGN_RIGHT,
                           color_white, SYMBOL_CROSSHAIRS_GPS);
        }
        else
        {
            gfx_drawSymbol(layout.top_pos, layout.top_symbol_size, TEXT_ALIGN_RIGHT,
                           color_white, SYMBOL_CROSSHAIRS);
        }
    }
}
#endif

#if CONFIG_SCREEN_HEIGHT >= 300
/*
 * One of the 4x3 cells of the quick menu, laid out as the keypad
 */
static void _ui_drawQuickCell(uint8_t cell, char key, const char *name,
                              const char *value, bool focused)
{
    const uint16_t w = 72;
    const uint16_t h = 57;
    const point_t  pos = { (int16_t)(8 + (cell % 3) * 76),
                           (int16_t)(42 + (cell / 3) * 61) };
    const char     key_str[2] = { key, '\0' };
    const bool     available = value != NULL;

    gfx_drawRect(pos, w, h, color_card, true);
    if (focused)
        gfx_drawRect(pos, w, h, yellow_fab413, false);

    // TEXT_ALIGN_CENTER refers to the whole screen, not to the cell
    const char *lines[3] = { key_str, name, available ? value : "pronto" };
    const color_t colors[3] = { available ? yellow_fab413 : color_grey,
                                available ? color_white : color_grey,
                                available ? color_soft : color_grey };
    for (uint8_t i = 0; i < 3; i++)
    {
        uint16_t text_w = gfx_getTextWidth(FONT_SIZE_8PT, lines[i]);
        point_t  text_pos = { (int16_t)(pos.x + (w - (int16_t)text_w) / 2),
                              (int16_t)(pos.y + 16 + i * 18) };
        gfx_print(text_pos, FONT_SIZE_8PT, TEXT_ALIGN_LEFT, colors[i], "%s",
                  lines[i]);
    }
}
#endif

bool _ui_drawMacroMenu(ui_state_t* ui_state)
{
#if CONFIG_SCREEN_HEIGHT >= 300
    static const char *const focus_names[] =
    {
        [QUICK_SQUELCH]    = "Perilla: silenciador",
        [QUICK_POWER]      = "Perilla: potencia",
        [QUICK_TONE]       = "Perilla: tono",
        [QUICK_BRIGHTNESS] = "Perilla: brillo"
    };
    const channel_t *ch = &last_state.channel;
    const uint8_t focus = ui_state->quick_focus;
    const bool fm = (ch->mode == OPMODE_FM);
    char buf[16];

    _ui_drawTitle("Menú rápido");

    const char *mode = "FM";
    if (ch->mode == OPMODE_M17)
        mode = "M17";
    else if (ch->mode == OPMODE_DSTAR)
        mode = "D-Star";
    _ui_drawQuickCell(0, '1', "Modo", mode, false);

    if (ch->power < 1000u)
        sniprintf(buf, sizeof(buf), "%u mW", (unsigned)ch->power);
    else if ((ch->power % 1000u) == 0u)
        sniprintf(buf, sizeof(buf), "%u W", (unsigned)(ch->power / 1000u));
    else
        sniprintf(buf, sizeof(buf), "%u.%u W", (unsigned)(ch->power / 1000u),
                  (unsigned)((ch->power % 1000u) / 100u));
    _ui_drawQuickCell(1, '2', "Potencia", buf, focus == QUICK_POWER);

    if (fm)
    {
        uint16_t tone = ctcss_tone[ch->fm.txTone];
        const char *use = "";
        if (ch->fm.txToneEn && ch->fm.rxToneEn)
            use = "TR ";
        else if (ch->fm.txToneEn)
            use = "T ";
        else if (ch->fm.rxToneEn)
            use = "R ";

        // The frequency is also shown while it is being chosen
        if ((use[0] == '\0') && (focus != QUICK_TONE))
            sniprintf(buf, sizeof(buf), "No");
        else
            sniprintf(buf, sizeof(buf), "%s%u.%u", use, tone / 10u, tone % 10u);
        _ui_drawQuickCell(2, '3', "Tono", buf, focus == QUICK_TONE);
        _ui_drawQuickCell(3, '4', "Ancho",
                          (ch->bandwidth == BW_12_5) ? "12.5k" : "25k", false);
    }
    else
    {
        // Reflector commands take the place of the settings that only FM has
        _ui_drawQuickCell(2, '3', "Reflector", "Soltar", false);
        _ui_drawQuickCell(3, '4', "Reflector", "Info", false);
    }

    _ui_drawQuickCell(4, '5', "Doble",
                      last_state.settings.dual_watch ? currentLanguage->on
                                                     : currentLanguage->off, false);
    _ui_drawQuickCell(5, '6', "Escáner", NULL, false);

    const char *linked = "No";
    if (ch->mode == OPMODE_M17)
        linked = last_state.settings.m17_linked[0]
                 ? last_state.settings.m17_linked : "Elegir";
    else if (ch->mode == OPMODE_DSTAR)
        linked = last_state.settings.dstar_linked[0]
                 ? last_state.settings.dstar_linked : "Elegir";
    _ui_drawQuickCell(6, '7', "Reflector", linked, false);
    _ui_drawQuickCell(7, '8', "Baliza", "Enviar", false);
    _ui_drawQuickCell(8, '9', "Bloqueo",
                      ui_state->input_locked ? currentLanguage->on
                                             : currentLanguage->off, false);

    sniprintf(buf, sizeof(buf), "%u", (unsigned)last_state.settings.brightness);
    _ui_drawQuickCell(9, '*', "Brillo", buf, focus == QUICK_BRIGHTNESS);
    sniprintf(buf, sizeof(buf), "%u", (unsigned)last_state.settings.sqlLevel);
    _ui_drawQuickCell(10, '0', "Silenc.", buf, focus == QUICK_SQUELCH);
    _ui_drawQuickCell(11, '#', "Editar", NULL, false);

    _ui_drawFooter(focus_names[focus], macro_latched ? "SK1: salir" : NULL);
    return true;
#else
    // Header
    _ui_drawMacroTop();

    point_t row1 = layout.line1_pos;
    point_t row2 = { layout.line1_pos.x,
                     (int16_t)(layout.line1_pos.y + (layout.line3_large_pos.y - layout.line1_pos.y) / 2) };
    point_t row3 = layout.line3_large_pos;
    fontSize_t mf = layout.top_font;

    // First row
    if (last_state.channel.mode == OPMODE_FM)
    {
#if defined(CONFIG_UI_NO_KEYBOARD)
        if (ui_state->macro_menu_selected == 0)
#endif
            gfx_print(row1, mf, TEXT_ALIGN_LEFT, yellow_fab413, "1");
        uint16_t tone = ctcss_tone[last_state.channel.fm.txTone];
        gfx_print(row1, mf, TEXT_ALIGN_LEFT, color_white, "  %s %d.%d",
                  _ui_getToneEnabledString(last_state.channel.fm.txToneEn,
                                           last_state.channel.fm.rxToneEn, true),
                  (tone / 10), (tone % 10));
#if defined(CONFIG_UI_NO_KEYBOARD)
        if (ui_state->macro_menu_selected == 1)
#endif
        gfx_print(row1, mf, TEXT_ALIGN_CENTER, yellow_fab413, "2      ");
        gfx_print(row1, mf, TEXT_ALIGN_CENTER, color_white,   "    T-");
#if defined(CONFIG_UI_NO_KEYBOARD)
        if (ui_state->macro_menu_selected == 2)
#endif
        gfx_print(row1, mf, TEXT_ALIGN_RIGHT, yellow_fab413, "3     ");
        gfx_print(row1, mf, TEXT_ALIGN_RIGHT, color_white, "T+");
    }
    else
    {
        /* Digital modes (M17 / D-Star): quick reflector controls */
        gfx_print(row1, mf, TEXT_ALIGN_LEFT, yellow_fab413, "1");
        gfx_print(row1, mf, TEXT_ALIGN_LEFT, color_white, "  Refl");
        gfx_print(row1, mf, TEXT_ALIGN_CENTER, yellow_fab413, "2       ");
        gfx_print(row1, mf, TEXT_ALIGN_CENTER, color_white,   "   Unlk");
        gfx_print(row1, mf, TEXT_ALIGN_RIGHT, yellow_fab413, "3      ");
        gfx_print(row1, mf, TEXT_ALIGN_RIGHT, color_white, "Info");
    }

    // Second row
#if defined(CONFIG_UI_NO_KEYBOARD)
    if (ui_state->macro_menu_selected == 3)
#endif
    gfx_print(row2, mf, TEXT_ALIGN_LEFT, yellow_fab413, "4");
    if (last_state.channel.mode == OPMODE_FM)
    {
        gfx_print(row2, mf, TEXT_ALIGN_LEFT, color_white,
                  (last_state.channel.bandwidth == BW_12_5) ? "  12.5k" : "  25k");
    }
    else
    {
        gfx_print(row2, mf, TEXT_ALIGN_LEFT, color_white,
                  last_state.settings.dual_watch ? "  DW:ON" : "  DW:OF");
    }

#if defined(CONFIG_UI_NO_KEYBOARD)
    if (ui_state->macro_menu_selected == 4)
#endif
    gfx_print(row2, mf, TEXT_ALIGN_CENTER, yellow_fab413, "5       ");
    switch(last_state.channel.mode)
    {
        case OPMODE_FM:
            gfx_print(row2, mf, TEXT_ALIGN_CENTER, color_white, "    FM");
            break;
        case OPMODE_DMR:
            gfx_print(row2, mf, TEXT_ALIGN_CENTER, color_white, "    DMR");
            break;
#ifdef CONFIG_M17
        case OPMODE_M17:
            gfx_print(row2, mf, TEXT_ALIGN_CENTER, color_white, "    M17");
            break;
#endif
#ifdef CONFIG_DSTAR
        case OPMODE_DSTAR:
            gfx_print(row2, mf, TEXT_ALIGN_CENTER, color_white, "    DSTR");
            break;
#endif
    }

#if defined(CONFIG_UI_NO_KEYBOARD)
    if (ui_state->macro_menu_selected == 5)
#endif
    gfx_print(row2, mf, TEXT_ALIGN_RIGHT, yellow_fab413, "6       ");
    unsigned int power_int = (last_state.channel.power / 1000);
    unsigned int power_dec = (last_state.channel.power % 1000) / 100;
    if (power_dec == 0)
        gfx_print(row2, mf, TEXT_ALIGN_RIGHT, color_white, "%dW", power_int);
    else
        gfx_print(row2, mf, TEXT_ALIGN_RIGHT, color_white, "%d.%dW", power_int, power_dec);

    // Third row
#if defined(CONFIG_UI_NO_KEYBOARD)
    if (ui_state->macro_menu_selected == 6)
#endif
    gfx_print(row3, mf, TEXT_ALIGN_LEFT, yellow_fab413, "7");
#ifdef CONFIG_SCREEN_BRIGHTNESS
    gfx_print(row3, mf, TEXT_ALIGN_LEFT, color_white, "  B- %d",
              state.settings.brightness);
#endif
#if defined(CONFIG_UI_NO_KEYBOARD)
    if (ui_state->macro_menu_selected == 7)
#endif
    gfx_print(row3, mf, TEXT_ALIGN_CENTER, yellow_fab413, "8      ");
#ifdef CONFIG_SCREEN_BRIGHTNESS
    gfx_print(row3, mf, TEXT_ALIGN_CENTER, color_white, "    B+");
#endif
#if defined(CONFIG_UI_NO_KEYBOARD)
    if (ui_state->macro_menu_selected == 8)
#endif
    gfx_print(row3, mf, TEXT_ALIGN_RIGHT, yellow_fab413, "9       ");
    gfx_print(row3, mf, TEXT_ALIGN_RIGHT, color_white,
              ui_state->input_locked ? "Unlk" : "Lck");

    // Draw S-meter bar
    _ui_drawMainBottom();
    return true;
#endif
}
