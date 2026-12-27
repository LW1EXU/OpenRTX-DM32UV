/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 * 
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#ifndef UI_DEFAULT_H
#define UI_DEFAULT_H

#include <stdbool.h>
#include "core/state.h"
#include "core/graphics.h"
#include "interfaces/keyboard.h"
#include <stdint.h>
#include "core/event.h"
#include "hwconfig.h"
#include "core/ui.h"

// Maximum menu entry length
#define MAX_ENTRY_LEN 28
// Frequency digits
#define FREQ_DIGITS 7
// Time & Date digits
#define TIMEDATE_DIGITS 10
// Max number of UI events
#define MAX_NUM_EVENTS 16

enum uiScreen
{
    MAIN_VFO = 0,
    MAIN_VFO_INPUT,
    MAIN_MEM,
    MODE_VFO,
    MODE_MEM,
    MENU_TOP,
    MENU_BANK,
    MENU_CHANNEL,
    MENU_CONTACTS,
    MENU_GPS,
    MENU_APRS,
    MENU_APRS_DETAIL,
    MENU_SAT_LIST,
    MENU_SAT_TRACK,
    SETTINGS_SAT,
    MENU_SETTINGS,
    MENU_BACKUP_RESTORE,
    MENU_BACKUP,
    MENU_RESTORE,
    MENU_INFO,
    MENU_ABOUT,
    SETTINGS_TIMEDATE,
    SETTINGS_TIMEDATE_SET,
    SETTINGS_DISPLAY,
    SETTINGS_GPS,
    SETTINGS_RADIO,
    SETTINGS_M17,
#ifdef CONFIG_DSTAR
    SETTINGS_DSTAR,
#endif
    SETTINGS_FM,
    SETTINGS_APRS,
    MENU_REFLECTOR,
    SETTINGS_ACCESSIBILITY,
    SETTINGS_RESET2DEFAULTS,
    SETTINGS_TX,
    SETTINGS_AUDIO,
    SETTINGS_MODES,
    SETTINGS_SYSTEM,
    LOW_BAT
};

enum SetRxTx
{
    SET_RX = 0,
    SET_TX
};

// This enum is needed to have item numbers that match
// menu elements even if some elements may be missing (GPS)
enum menuItems
{
#ifndef CONFIG_NO_CODEPLUG
    M_BANK,
    M_CHANNEL,
    M_CONTACTS,
#endif
    M_APRS,
    M_SATELLITES,
#ifdef CONFIG_GPS
    M_GPS,
#endif
    M_SETTINGS,
    M_INFO
};

enum settingsItems
{
    S_RADIO = 0,
    S_TX,
    S_AUDIO,
    S_DISPLAY,
    S_MODES,
#if defined(CONFIG_GPS)
    S_GPS,
#elif defined(CONFIG_RTC)
    S_TIMEDATE,
#endif
    S_KEYS,
    S_SYSTEM
};

enum settingsModesItems
{
    MO_FM = 0,
#ifdef CONFIG_DSTAR
    MO_DSTAR,
#endif
#ifdef CONFIG_M17
    MO_M17,
#endif
    MO_APRS
};

enum settingsSystemItems
{
    SY_RESET2DEFAULTS = 0,
    SY_ABOUT
};

enum backupRestoreItems
{
    BR_BACKUP = 0,
    BR_RESTORE
};

enum displayItems
{
#ifdef CONFIG_SCREEN_BRIGHTNESS
    D_BRIGHTNESS = 0,
#endif
#ifdef CONFIG_SCREEN_CONTRAST
    D_CONTRAST,
#endif
    D_TIMER,
    D_DIM,
    D_BATTERY
};

#ifdef CONFIG_GPS
enum settingsGPSItems
{
    G_ENABLED = 0,
#ifdef CONFIG_RTC
    G_SET_TIME,
    G_TIMEZONE,
    G_TIMEDATE
#endif
};
#endif

enum settingsAccessibilityItems
{
    A_MACRO_LATCH = 0,
    A_LEVEL,
    A_PHONETIC,
};

/*
 * These entries are spread over three screens, SETTINGS_RADIO, SETTINGS_TX and
 * SETTINGS_AUDIO: see _ui_getRadioItem().
 */
enum settingsRadioItems
{
    R_OFFSET = 0,
    R_DIRECTION,
    R_STEP,
    R_POWER,
    R_DUALWATCH,
    R_MICGAIN,
    R_SPKGAIN,
    R_VOLBAR,
    R_RXSAVE,
    R_TOT,
    R_BCL,
    R_BEEP,
    R_ROGER,
    R_AMRX,
};

enum settingsM17Items
{
    M17_CALLSIGN = 0,
    M17_METATEXT,
    M17_CAN,
    M17_CAN_RX,
    M17_TX_POL,
    M17_RX_POL,
    M17_TX_ENGINE,
    M17_RXALL,
    M17_DEVTRIM,
    M17_REFLECTOR,
    M17_TXTEST
};

#ifdef CONFIG_DSTAR
enum settingsDstarItems
{
    DSTAR_CALLSIGN = 0,
    DSTAR_URCALL,
    DSTAR_RPT1,
    DSTAR_RPT2,
    DSTAR_SUFFIX,
    DSTAR_TXMSG,
    DSTAR_AGC,
    DSTAR_REFLECTOR
};
#endif

enum settingsAprsItems
{
    APRS_EN = 0,
    APRS_FREQ,
    APRS_SSID,
    APRS_INTERVAL,
    APRS_SMART,
    APRS_TXDELAY,
    APRS_BEACON
};

enum menuReflectorItems
{
    REFL_ITEM_ACTION = 0,
    REFL_ITEM_PRESET,
    REFL_ITEM_PREFIX,
    REFL_ITEM_NUMBER,
    REFL_ITEM_MODULE,
    REFL_ITEM_APPLY
};

enum settingsFMItems
{
    CTCSS_Tone,
    CTCSS_Enabled
};

/**
 * Struct containing a set of positions and sizes that get
 * calculated for the selected display size.
 * Using these parameters make the UI automatically adapt
 * To displays of different sizes
 */
typedef struct layout_t
{
    uint16_t hline_h;
    uint16_t top_h;
    uint16_t line1_h;
    uint16_t line2_h;
    uint16_t line3_h;
    uint16_t line3_large_h;
    uint16_t line4_h;
    uint16_t menu_h;
    uint16_t bottom_h;
    uint16_t bottom_pad;
    uint16_t status_v_pad;
    uint16_t horizontal_pad;
    uint16_t text_v_offset;
    point_t top_pos;
    point_t line1_pos;
    point_t line2_pos;
    point_t line3_pos;
    point_t line3_large_pos;
    point_t line4_pos;
    point_t bottom_pos;
    fontSize_t top_font;
    symbolSize_t top_symbol_size;
    fontSize_t line1_font;
    symbolSize_t line1_symbol_size;
    fontSize_t line2_font;
    symbolSize_t line2_symbol_size;
    fontSize_t line3_font;
    symbolSize_t line3_symbol_size;
    fontSize_t line3_large_font;
    fontSize_t line4_font;
    symbolSize_t line4_symbol_size;
    fontSize_t bottom_font;
    fontSize_t input_font;
    fontSize_t menu_font;
    fontSize_t message_font;
} layout_t;

/**
 * Screens that open other screens and that remember their selected entry.
 */
enum menuPositions
{
    POS_TOP = 0,
    POS_SETTINGS,
    POS_MODES,
    POS_GPS,
    POS_SYSTEM,
    POS_NUM
};

/**
 * Value of the quick menu changed by the knob and by the arrow keys.
 */
enum quickMenuFocus
{
    QUICK_SQUELCH = 0,
    QUICK_POWER,
    QUICK_TONE,
    QUICK_BRIGHTNESS
};

/**
 * This structs contains state variables internal to the
 * UI that need to be kept between executions of the UI
 * This state does not need to be saved on device poweroff
 */
typedef struct ui_state_t
{
    // Index of the currently selected menu entry
    uint8_t menu_selected;
    // Entry to select again when going back to a parent menu
    uint8_t menu_position[POS_NUM];
    uint8_t quick_focus;
    // If true we can change a menu entry value with UP/DOWN
    bool edit_mode;
    bool input_locked;
    // Variables used for VFO input
    uint8_t input_number;
    uint8_t input_position;
    uint8_t input_set;
    long long last_keypress;
    freq_t new_rx_frequency;
    freq_t new_tx_frequency;
    char new_rx_freq_buf[14];
    char new_tx_freq_buf[14];
    size_t m17_meta_text_scroll_position;
    long long m17_meta_text_last_scroll_tick;
    char new_message[53];
    bool edit_message;
#ifdef CONFIG_RTC
    // Variables used for Time & Date input
    datetime_t new_timedate;
    char new_date_buf[9];
    char new_time_buf[9];
#endif
    char new_callsign[10];
    freq_t new_offset;
    // Which state to return to when we exit menu
    uint8_t last_main_state;
    // Reflector quick-selector state (shared by D-Star and M17)
    bool    refl_is_dstar;
    uint8_t refl_action;
    uint8_t refl_preset;
    uint8_t refl_prefix;
    uint16_t refl_num;
    char    refl_mod;
    char    refl_code[4];
    uint8_t aprs_selected;
#if defined(CONFIG_UI_NO_KEYBOARD)
    uint8_t macro_menu_selected;
#endif // UI_NO_KEYBOARD
}
ui_state_t;

extern layout_t layout;
extern state_t last_state;
extern bool    macro_latched;
extern const char *menu_items[];
extern const char *settings_items[];
extern const char *settings_modes_items[];
extern const char *settings_system_items[];
extern const char *display_items[];
extern const char *settings_gps_items[];
extern const char *settings_radio_items[];
extern const char *settings_m17_items[];
#ifdef CONFIG_DSTAR
extern const char *settings_dstar_items[];
#endif
extern const char *settings_fm_items[];
extern const char *settings_aprs_items[];
extern const char *menu_reflector_items[];
extern const char * settings_accessibility_items[];
extern const char *backup_restore_items[];
extern const char *info_items[];
extern const char *authors[];
extern const uint8_t menu_num;
extern const uint8_t settings_num;
extern const uint8_t settings_modes_num;
extern const uint8_t settings_system_num;
extern const uint8_t display_num;
extern const uint8_t settings_gps_num;
extern const uint8_t settings_radio_num;
extern const uint8_t settings_m17_num;
#ifdef CONFIG_DSTAR
extern const uint8_t settings_dstar_num;
#endif
extern const uint8_t settings_fm_num;
extern const uint8_t settings_aprs_num;
extern const uint8_t menu_reflector_num;
extern const uint8_t settings_accessibility_num;
extern const uint8_t backup_restore_num;
extern const uint8_t info_num;
extern const uint8_t author_num;
extern const color_t color_black;
extern const color_t color_grey;
extern const color_t color_white;
extern const color_t yellow_fab413;

/**
 * Get the radio setting shown in a row of SETTINGS_RADIO, SETTINGS_TX or
 * SETTINGS_AUDIO.
 *
 * @param screen: one of the three screens.
 * @param index: row of the screen.
 * @return entry of settingsRadioItems, or -1 if the row does not exist.
 */
int _ui_getRadioItem(uint8_t screen, uint8_t index);

#if CONFIG_SCREEN_HEIGHT >= 300
// Secondary text, readable on black
extern const color_t color_soft;
// Background of the cards
extern const color_t color_card;

/**
 * Draw the battery icon or percentage on the right side of the top bar.
 */
void _ui_drawBattery();
#endif

/**
 * Draw the title of a menu screen on the top bar.
 */
void _ui_drawTitle(const char *title);

/**
 * Draw what the green and red keys do at the bottom of the screen. Only the
 * tall screens have room for it, on the others it does nothing.
 *
 * @param left: text on the left side.
 * @param right: text on the right side, can be NULL.
 */
// Icons printed on the two keys beside the arrows, to begin a footer hint with
#define KEY_ICON_MENU "\1"
#define KEY_ICON_BACK "\2"
#define KEY_ICON_W    18
void _ui_drawFooter(const char *left, const char *right);

#endif /* UI_DEFAULT_H */
