/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

/*
 * The graphical user interface (GUI) works by splitting the screen in
 * horizontal rows, with row height depending on vertical resolution.
 *
 * The general screen layout is composed by an upper status bar at the
 * top of the screen and a lower status bar at the bottom.
 * The central portion of the screen is filled by two big text/number rows
 * And a small row.
 *
 * Below is shown the row height for two common display densities.
 *
 *        160x128 display (MD380)            Recommended font size
 *      ┌─────────────────────────┐
 *      │  top_status_bar (16px)  │  8 pt (11 px) font with 2 px vertical padding
 *      │      top_pad (4px)      │  4 px padding
 *      │      Line 1 (20px)      │  8 pt (11 px) font with 4 px vertical padding
 *      │      Line 2 (20px)      │  8 pt (11 px) font with 4 px vertical padding
 *      │                         │
 *      │      Line 3 (40px)      │  16 pt (xx px) font with 6 px vertical padding
 *      │ RSSI+squelch bar (20px) │  20 px
 *      │      bottom_pad (4px)   │  4 px padding
 *      └─────────────────────────┘
 *
 *         128x64 display (GD-77)
 *      ┌─────────────────────────┐
 *      │  top_status_bar (11 px) │  6 pt (9 px) font with 1 px vertical padding
 *      │      top_pad (1px)      │  1 px padding
 *      │      Line 1 (10px)      │  6 pt (9 px) font without vertical padding
 *      │      Line 2 (10px)      │  6 pt (9 px) font with 2 px vertical padding
 *      │      Line 3 (18px)      │  12 pt (xx px) font with 0 px vertical padding
 *      │ RSSI+squelch bar (11px) │  11 px
 *      │      bottom_pad (1px)   │  1 px padding
 *      └─────────────────────────┘
 *
 *         128x48 display (RD-5R)
 *      ┌─────────────────────────┐
 *      │  top_status_bar (11 px) │  6 pt (9 px) font with 1 px vertical padding
 *      ├─────────────────────────┤  1 px line
 *      │      Line 2 (10px)      │  8 pt (11 px) font with 4 px vertical padding
 *      │      Line 3 (18px)      │  8 pt (11 px) font with 4 px vertical padding
 *      └─────────────────────────┘
 */

#include <stdio.h>
#include <stdint.h>
#include <stdlib.h>
#include <math.h>
#include <pthread.h>
#include "ui/ui_default.h"
#include "rtx/rtx.h"
#include "interfaces/platform.h"
#include "interfaces/display.h"
#include "interfaces/cps_io.h"
#include "interfaces/nvmem.h"
#include "interfaces/delays.h"
#include <string.h>
#include "core/battery.h"
#include "core/input.h"
#include "core/utils.h"
#include "core/sat_store.h"
#include "core/sat_tracker.h"
#include "hwconfig.h"
#include "core/voicePromptUtils.h"
#include "core/beeps.h"
#include "core/reflectors.h"
#include "protocols/APRS/aprs.h"

/* UI main screen functions, their implementation is in "ui_main.c" */
extern void _ui_drawMainBackground();
extern void _ui_drawMainTop(ui_state_t* ui_state);
extern void _ui_drawVFOMiddle();
extern void _ui_drawMEMMiddle();
extern void _ui_drawVFOBottom();
extern void _ui_drawMEMBottom();
#if CONFIG_SCREEN_HEIGHT >= 300
extern void _ui_updateActivity();
#endif
extern void _ui_drawMainVFO(ui_state_t* ui_state);
extern void _ui_drawMainVFOInput(ui_state_t* ui_state);
extern void _ui_drawMainMEM(ui_state_t* ui_state);
/* UI menu functions, their implementation is in "ui_menu.c" */
extern void _ui_drawMenuTop(ui_state_t* ui_state);
extern void _ui_drawMenuBank(ui_state_t* ui_state);
extern void _ui_drawMenuChannel(ui_state_t* ui_state);
extern void _ui_drawMenuContacts(ui_state_t* ui_state);
#ifdef CONFIG_GPS
extern void _ui_drawMenuGPS();
extern void _ui_drawSettingsGPS(ui_state_t* ui_state);
#endif
extern void _ui_drawMenuAprs(ui_state_t* ui_state);
extern void _ui_drawMenuAprsDetail(ui_state_t* ui_state);
extern void _ui_drawMenuSatList(ui_state_t* ui_state);
extern void _ui_drawMenuSatTrack(ui_state_t* ui_state);
extern void _ui_drawSettingsSat(ui_state_t* ui_state);
extern void ui_sat_refreshList(void);
extern size_t ui_sat_getListCount(void);
extern bool ui_sat_getListEntry(size_t idx, uint8_t *satIdxOut);
extern bool ui_sat_getListPass(size_t idx, uint8_t *satIdxOut, const sat_pass_t **passOut);
extern void ui_sat_cycleSetting(uint8_t item);
extern bool ui_sat_isResetArmed(void);
extern void _ui_drawSettingsAccessibility(ui_state_t* ui_state);
extern void _ui_drawMenuSettings(ui_state_t* ui_state);
extern void _ui_drawMenuBackupRestore(ui_state_t* ui_state);
extern void _ui_drawMenuBackup(ui_state_t* ui_state);
extern void _ui_drawMenuRestore(ui_state_t* ui_state);
extern void _ui_drawMenuInfo(ui_state_t* ui_state);
extern void _ui_drawMenuAbout(ui_state_t* ui_state);
#ifdef CONFIG_RTC
extern void _ui_drawSettingsTimeDate();
extern void _ui_drawSettingsTimeDateSet(ui_state_t* ui_state);
#endif
extern void _ui_drawSettingsDisplay(ui_state_t* ui_state);
extern void _ui_drawSettingsM17(ui_state_t* ui_state);
#ifdef CONFIG_DSTAR
extern void _ui_drawSettingsDstar(ui_state_t* ui_state);
#endif
extern void _ui_drawSettingsFM(ui_state_t* ui_state);
extern void _ui_drawSettingsAprs(ui_state_t* ui_state);
extern void _ui_drawMenuReflector(ui_state_t* ui_state);
extern void _ui_drawSettingsVoicePrompts(ui_state_t* ui_state);
extern void _ui_drawSettingsReset2Defaults(ui_state_t* ui_state);
extern void _ui_drawSettingsRadio(ui_state_t* ui_state);
extern void _ui_drawSettingsModes(ui_state_t* ui_state);
extern void _ui_drawSettingsSystem(ui_state_t* ui_state);
extern bool _ui_drawMacroMenu(ui_state_t* ui_state);
extern void _ui_reset_menu_anouncement_tracking();
// TODO: get these from ui strings / currentLanguage
const char *menu_items[] =
{
#ifndef CONFIG_NO_CODEPLUG
    "Zonas",
    "Canales",
    "Contactos",
#endif
    "APRS",
    "Satélites",
#ifdef CONFIG_GPS
    "GPS",
#endif
    "Ajustes",
    "Información"
};

const char *settings_items[] =
{
    "Radio",
    "Transmisión",
    "Audio",
    "Pantalla",
    "Modos",
#if defined(CONFIG_GPS)
    "GPS y hora",
#elif defined(CONFIG_RTC)
    "Fecha y hora",
#endif
    "Teclas",
    "Sistema"
};

const char *settings_modes_items[] =
{
    "FM",
#ifdef CONFIG_DSTAR
    "D-Star",
#endif
#ifdef CONFIG_M17
    "M17",
#endif
    "APRS"
};

const char *settings_system_items[] =
{
    "Restablecer",
    "Acerca de"
};

const char *display_items[] =
{
#ifdef CONFIG_SCREEN_BRIGHTNESS
    "Brillo",
#endif
#ifdef CONFIG_SCREEN_CONTRAST
    "Contraste",
#endif
    "Reposo",
    "Brillo reposo",
    "Ícono batería"
};

#ifdef CONFIG_GPS
const char *settings_gps_items[] =
{
    "GPS",
#ifdef CONFIG_RTC
    "Hora por GPS",
    "Huso horario",
    "Fecha y hora"
#endif
};
#endif

const char *settings_radio_items[] =
{
    "Corrimiento",
    "Sentido",
    "Paso",
    "Potencia",
    "Doble escucha",
    "Micrófono",
    "Parlante",
    "Barra volumen",
    "Ahorro RX",
    "Tiempo máximo",
    "Canal ocupado",
    "Tono teclas",
    "Tono final",
    "Banda aérea",
};

const char * settings_m17_items[] =
{
    "Indicativo",
    "Mensaje",
    "CAN",
    "Filtrar CAN",
    "Polaridad TX",
    "Polaridad RX",
    "Motor TX",
    "Recibir todo",
    "Desviación",
    "Reflector",
    "Prueba TX"
};

#ifdef CONFIG_DSTAR
const char * settings_dstar_items[] =
{
    "Indicativo",
    "Destino UR",
    "RPT1",
    "RPT2",
    "Sufijo",
    "Mensaje",
    "Mejora de voz",
    "Reflector"
};
#endif

const char* settings_fm_items[] =
{
    "Tono CTCSS",
    "Usar tono"
};

const char* settings_aprs_items[] =
{
    "Activado",
    "Frecuencia",
    "SSID",
    "Intervalo",
    "SmartBeacon",
    "Retardo TX",
    "Baliza"
};

const char* menu_reflector_items[] =
{
    "Acción",
    "Favorito",
    "Prefijo",
    "Número",
    "Módulo",
    "Aplicar"
};

const char * settings_accessibility_items[] =
{
    "Fijar con SK1",
    "Voz",
    "Deletreo"
};

const char *backup_restore_items[] =
{
    "Guardar copia",
    "Restaurar copia"
};

const char *info_items[] =
{
    "Versión",
    "Batería",
    "Carga",
    "Señal",
    "Memoria usada",
    "Banda",
    "VHF",
    "UHF",
    "Placa",
#ifdef PLATFORM_DM32UV
    "Variante RF",
    "Calibración",
    "Ruido/RSSI",
    "ADC 0 a 3",
    "ADC 4 a 7",
    "DAC potencia",
#endif
#ifdef PLATFORM_TTWRPLUS
    "Radio",
    "Radio FW",
#endif
};

const char *authors[] =
{
    "Santiago LW1EXU", // Author of this fork, first
    "Niccolo' IU2KIN",
    "Silvano IU2KWO",
    "Federico IU2NUO",
    "Fred IU2NRO",
    "Joseph VK7JS",
    "Morgan ON4MOD",
    "Marco DM4RCO"
};

static const char *symbols_ITU_T_E161[] =
{
    " 0",
    ",.?1",
    "abc2ABC",
    "def3DEF",
    "ghi4GHI",
    "jkl5JKL",
    "mno6MNO",
    "pqrs7PQRS",
    "tuv8TUV",
    "wxyz9WXYZ",
    "-/*",
    "#"
};

static const char *symbols_ITU_T_E161_callsign[] =
{
    "0 ",
    "1",
    "ABC2",
    "DEF3",
    "GHI4",
    "JKL5",
    "MNO6",
    "PQRS7",
    "TUV8",
    "WXYZ9",
    "-/",
    ""
};

// Calculate number of menu entries
const uint8_t menu_num = sizeof(menu_items)/sizeof(menu_items[0]);
const uint8_t settings_num = sizeof(settings_items)/sizeof(settings_items[0]);
const uint8_t settings_modes_num = sizeof(settings_modes_items)/sizeof(settings_modes_items[0]);
const uint8_t settings_system_num = sizeof(settings_system_items)/sizeof(settings_system_items[0]);
const uint8_t display_num = sizeof(display_items)/sizeof(display_items[0]);
#ifdef CONFIG_GPS
const uint8_t settings_gps_num = sizeof(settings_gps_items)/sizeof(settings_gps_items[0]);
#endif
const uint8_t settings_radio_num = sizeof(settings_radio_items)/sizeof(settings_radio_items[0]);
#ifdef CONFIG_M17
const uint8_t settings_m17_num = sizeof(settings_m17_items)/sizeof(settings_m17_items[0]);
#endif
#ifdef CONFIG_DSTAR
const uint8_t settings_dstar_num = sizeof(settings_dstar_items)/sizeof(settings_dstar_items[0]);
#endif
const uint8_t settings_fm_num = sizeof(settings_fm_items) / sizeof(settings_fm_items[0]);
const uint8_t settings_aprs_num = sizeof(settings_aprs_items) / sizeof(settings_aprs_items[0]);
const uint8_t menu_reflector_num = sizeof(menu_reflector_items) / sizeof(menu_reflector_items[0]);
const uint8_t settings_accessibility_num = sizeof(settings_accessibility_items)/sizeof(settings_accessibility_items[0]);
const uint8_t backup_restore_num = sizeof(backup_restore_items)/sizeof(backup_restore_items[0]);
const uint8_t info_num = sizeof(info_items)/sizeof(info_items[0]);
const uint8_t author_num = sizeof(authors)/sizeof(authors[0]);

// Radio settings shown by each one of the three screens they are spread over
static const uint8_t radio_page[] =
{
    R_OFFSET, R_DIRECTION, R_STEP, R_DUALWATCH, R_RXSAVE, R_AMRX
};
static const uint8_t tx_page[] = { R_POWER, R_TOT, R_BCL };
static const uint8_t audio_page[] =
{
    R_MICGAIN, R_SPKGAIN, R_VOLBAR, R_BEEP, R_ROGER
};

const color_t color_black = {0, 0, 0, 255};
const color_t color_grey = {60, 60, 60, 255};
const color_t color_white = {255, 255, 255, 255};
const color_t yellow_fab413 = {250, 180, 19, 255};
#if CONFIG_SCREEN_HEIGHT >= 300
const color_t color_soft = {166, 166, 172, 255};
const color_t color_card = {35, 35, 42, 255};
#endif

layout_t layout;
state_t last_state;
bool macro_latched;
static ui_state_t ui_state;
static bool macro_menu = false;
static bool layout_ready = false;
static bool redraw_needed = true;
static uint8_t about_parent = SETTINGS_SYSTEM; // Two menus lead to that screen

static bool standby = false;
static long long last_event_tick = 0;

// UI event queue (shared between main_thread status ticks and ui_thread keys)
static uint8_t evQueue_rdPos;
static uint8_t evQueue_wrPos;
static event_t evQueue[MAX_NUM_EVENTS];
static pthread_mutex_t evQueue_mtx = PTHREAD_MUTEX_INITIALIZER;
static volatile bool evQueue_statusPending = false;


static void _ui_calculateLayout(layout_t *layout)
{
    // Horizontal line height
    static const uint16_t hline_h = 1;
    // Compensate for fonts printing below the start position
    static const uint16_t text_v_offset = 1;

    // Calculate UI layout depending on vertical resolution
    // Baofeng DM-32UV (240x320 vertical TFT with ~10px side & ~6px top/bottom bezel)
    #if CONFIG_SCREEN_HEIGHT >= 300

    static const uint16_t top_h = 34;
    static const uint16_t top_pad = 10;
    static const uint16_t line1_h = 26;
    static const uint16_t line2_h = 30;
    static const uint16_t line3_h = 28;
    static const uint16_t line3_large_h = 62;
    static const uint16_t line4_h = 28;
    static const uint16_t menu_h = 28;
    static const uint16_t bottom_h = 42;
    static const uint16_t bottom_pad = 8;
    static const uint16_t status_v_pad = 6;
    static const uint16_t small_line_v_pad = 4;
    static const uint16_t big_line_v_pad = 8;
    static const uint16_t horizontal_pad = 10;

    static const fontSize_t   top_font = FONT_SIZE_10PT;
    static const symbolSize_t top_symbol_size = SYMBOLS_SIZE_8PT;
    static const fontSize_t   line1_font = FONT_SIZE_12PT;
    static const symbolSize_t line1_symbol_size = SYMBOLS_SIZE_8PT;
    static const fontSize_t   line2_font = FONT_SIZE_12PT;
    static const symbolSize_t line2_symbol_size = SYMBOLS_SIZE_8PT;
    static const fontSize_t   line3_font = FONT_SIZE_10PT;
    static const symbolSize_t line3_symbol_size = SYMBOLS_SIZE_8PT;
    static const fontSize_t   line4_font = FONT_SIZE_10PT;
    static const symbolSize_t line4_symbol_size = SYMBOLS_SIZE_8PT;
    const fontSize_t          message_font = FONT_SIZE_10PT;
    static const fontSize_t   line3_large_font = FONT_SIZE_24PT;
    static const fontSize_t   bottom_font = FONT_SIZE_8PT;
    static const fontSize_t   input_font = FONT_SIZE_16PT;
    static const fontSize_t   menu_font = FONT_SIZE_12PT;

    // Tytera MD380, MD-UV380 (160x128)
    #elif CONFIG_SCREEN_HEIGHT > 127

    // Height and padding shown in diagram at beginning of file
    static const uint16_t top_h = 16;
    static const uint16_t top_pad = 4;
    static const uint16_t line1_h = 20;
    static const uint16_t line2_h = 20;
    static const uint16_t line3_h = 20;
    static const uint16_t line3_large_h = 40;
    static const uint16_t line4_h = 20;
    static const uint16_t menu_h = 16;
    static const uint16_t bottom_h = 23;
    static const uint16_t bottom_pad = top_pad;
    static const uint16_t status_v_pad = 2;
    static const uint16_t small_line_v_pad = 2;
    static const uint16_t big_line_v_pad = 6;
    static const uint16_t horizontal_pad = 4;

    // Top bar font: 8 pt
    static const fontSize_t   top_font = FONT_SIZE_8PT;
    static const symbolSize_t top_symbol_size = SYMBOLS_SIZE_8PT;
    // Text line font: 8 pt
    static const fontSize_t line1_font = FONT_SIZE_8PT;
    static const symbolSize_t line1_symbol_size = SYMBOLS_SIZE_8PT;
    static const fontSize_t line2_font = FONT_SIZE_8PT;
    static const symbolSize_t line2_symbol_size = SYMBOLS_SIZE_8PT;
    static const fontSize_t line3_font = FONT_SIZE_8PT;
    static const symbolSize_t line3_symbol_size = SYMBOLS_SIZE_8PT;
    static const fontSize_t line4_font = FONT_SIZE_8PT;
    static const symbolSize_t line4_symbol_size = SYMBOLS_SIZE_8PT;
    // Message font
    const fontSize_t message_font = FONT_SIZE_6PT;
    // Frequency line font: 16 pt
    static const fontSize_t line3_large_font = FONT_SIZE_16PT;
    // Bottom bar font: 8 pt
    static const fontSize_t bottom_font = FONT_SIZE_8PT;
    // TimeDate/Frequency input font
    static const fontSize_t input_font = FONT_SIZE_12PT;
    // Menu font
    static const fontSize_t menu_font = FONT_SIZE_8PT;

    // Radioddity GD-77
    #elif CONFIG_SCREEN_HEIGHT > 63

    // Height and padding shown in diagram at beginning of file
    static const uint16_t top_h = 11;
    static const uint16_t top_pad = 1;
    static const uint16_t line1_h = 10;
    static const uint16_t line2_h = 10;
    static const uint16_t line3_h = 10;
    static const uint16_t line3_large_h = 16;
    static const uint16_t line4_h = 10;
    static const uint16_t menu_h = 10;
    static const uint16_t bottom_h = 15;
    static const uint16_t bottom_pad = 0;
    static const uint16_t status_v_pad = 1;
    static const uint16_t small_line_v_pad = 1;
    static const uint16_t big_line_v_pad = 0;
    static const uint16_t horizontal_pad = 4;

    // Top bar font: 6 pt
    static const fontSize_t   top_font = FONT_SIZE_6PT;
    static const symbolSize_t top_symbol_size = SYMBOLS_SIZE_6PT;
    // Middle line fonts: 5, 8, 8 pt
    static const fontSize_t line1_font = FONT_SIZE_6PT;
    static const symbolSize_t line1_symbol_size = SYMBOLS_SIZE_6PT;
    static const fontSize_t line2_font = FONT_SIZE_6PT;
    static const symbolSize_t line2_symbol_size = SYMBOLS_SIZE_6PT;
    static const fontSize_t line3_font = FONT_SIZE_6PT;
    static const symbolSize_t line3_symbol_size = SYMBOLS_SIZE_6PT;
    static const fontSize_t line3_large_font = FONT_SIZE_10PT;
    static const fontSize_t line4_font = FONT_SIZE_6PT;
    static const symbolSize_t line4_symbol_size = SYMBOLS_SIZE_6PT;
    // Message font
    const fontSize_t message_font = FONT_SIZE_6PT;
    // Bottom bar font: 6 pt
    static const fontSize_t bottom_font = FONT_SIZE_6PT;
    // TimeDate/Frequency input font
    static const fontSize_t input_font = FONT_SIZE_8PT;
    // Menu font
    static const fontSize_t menu_font = FONT_SIZE_6PT;

    // Radioddity RD-5R
    #elif CONFIG_SCREEN_HEIGHT > 47

    // Height and padding shown in diagram at beginning of file
    static const uint16_t top_h = 11;
    static const uint16_t top_pad = 1;
    static const uint16_t line1_h = 0;
    static const uint16_t line2_h = 10;
    static const uint16_t line3_h = 10;
    static const uint16_t line3_large_h = 18;
    static const uint16_t line4_h = 10;
    static const uint16_t menu_h = 10;
    static const uint16_t bottom_h = 0;
    static const uint16_t bottom_pad = 0;
    static const uint16_t status_v_pad = 1;
    static const uint16_t small_line_v_pad = 1;
    static const uint16_t big_line_v_pad = 0;
    static const uint16_t horizontal_pad = 4;

    // Top bar font: 6 pt
    static const fontSize_t   top_font = FONT_SIZE_6PT;
    static const symbolSize_t top_symbol_size = SYMBOLS_SIZE_6PT;
    // Middle line fonts: 16, 16
    static const fontSize_t line2_font = FONT_SIZE_6PT;
    static const fontSize_t line3_font = FONT_SIZE_6PT;
    static const fontSize_t line4_font = FONT_SIZE_6PT;
    static const fontSize_t line3_large_font = FONT_SIZE_12PT;
    // TimeDate/Frequency input font
    static const fontSize_t input_font = FONT_SIZE_8PT;
    // Menu font
    static const fontSize_t menu_font = FONT_SIZE_6PT;
    // Message font
    const fontSize_t message_font = FONT_SIZE_6PT;
    // Not present on this resolution
    static const fontSize_t line1_font = 0;
    static const fontSize_t bottom_font = 0;

    #else
    #error Unsupported vertical resolution!
    #endif

    // Calculate printing positions
    static const uint16_t top_pos   = top_h - status_v_pad - text_v_offset;
    static const uint16_t line1_pos = top_h + top_pad + line1_h - small_line_v_pad - text_v_offset;
    static const uint16_t line2_pos = top_h + top_pad + line1_h + line2_h - small_line_v_pad - text_v_offset;
    static const uint16_t line3_pos = top_h + top_pad + line1_h + line2_h + line3_h - small_line_v_pad - text_v_offset;
    static const uint16_t line4_pos = top_h + top_pad + line1_h + line2_h + line3_h + line4_h - small_line_v_pad - text_v_offset;
    static const uint16_t line3_large_pos = top_h + top_pad + line1_h + line2_h + line3_large_h - big_line_v_pad - text_v_offset;
    static const uint16_t bottom_pos = CONFIG_SCREEN_HEIGHT - bottom_pad - status_v_pad - text_v_offset;

    layout_t new_layout =
    {
        hline_h,
        top_h,
        line1_h,
        line2_h,
        line3_h,
        line3_large_h,
        line4_h,
        menu_h,
        bottom_h,
        bottom_pad,
        status_v_pad,
        horizontal_pad,
        text_v_offset,
        {horizontal_pad, top_pos},
        {horizontal_pad, line1_pos},
        {horizontal_pad, line2_pos},
        {horizontal_pad, line3_pos},
        {horizontal_pad, line3_large_pos},
        {horizontal_pad, line4_pos},
        {horizontal_pad, bottom_pos},
        top_font,
        top_symbol_size,
        line1_font,
        line1_symbol_size,
        line2_font,
        line2_symbol_size,
        line3_font,
        line3_symbol_size,
        line3_large_font,
        line4_font,
        line4_symbol_size,
        bottom_font,
        input_font,
        menu_font,
        message_font
    };

    memcpy(layout, &new_layout, sizeof(layout_t));
}

static void _ui_drawLowBatteryScreen()
{
    gfx_clearScreen();
    uint16_t bat_width = CONFIG_SCREEN_WIDTH / 2;
    uint16_t bat_height = CONFIG_SCREEN_HEIGHT / 3;
    point_t bat_pos = {CONFIG_SCREEN_WIDTH / 4, CONFIG_SCREEN_HEIGHT / 8};
    gfx_drawBattery(bat_pos, bat_width, bat_height, 10);
    point_t text_pos_1 = {0, CONFIG_SCREEN_HEIGHT * 2 / 3};
    point_t text_pos_2 = {0, CONFIG_SCREEN_HEIGHT * 2 / 3 + 16};

    gfx_print(text_pos_1,
              FONT_SIZE_6PT,
              TEXT_ALIGN_CENTER,
              color_white,
              currentLanguage->forEmergencyUse);
    gfx_print(text_pos_2,
              FONT_SIZE_6PT,
              TEXT_ALIGN_CENTER,
              color_white,
              currentLanguage->pressAnyButton);
}

static freq_t _ui_freq_add_digit(freq_t freq, uint8_t pos, uint8_t number)
{
    freq_t coefficient = 100;
    for(uint8_t i=0; i < FREQ_DIGITS - pos; i++)
    {
        coefficient *= 10;
    }
    return freq += number * coefficient;
}

#ifdef CONFIG_RTC
static void _ui_timedate_add_digit(datetime_t *timedate, uint8_t pos,
                                   uint8_t number)
{
    vp_flush();
    vp_queueInteger(number);
    if (pos == 2 || pos == 4)
        vp_queuePrompt(PROMPT_SLASH);
    // just indicates separation of date and time.
    if (pos==6) // start of time.
        vp_queueString("hh:mm", vpAnnounceCommonSymbols|vpAnnounceLessCommonSymbols);
    if (pos == 8)
        vp_queuePrompt(PROMPT_COLON);
    vp_play();

    switch(pos)
    {
        // Set date
        case 1:
            timedate->date += number * 10;
            break;
        case 2:
            timedate->date += number;
            break;
        // Set month
        case 3:
            timedate->month += number * 10;
            break;
        case 4:
            timedate->month += number;
            break;
        // Set year
        case 5:
            timedate->year += number * 10;
            break;
        case 6:
            timedate->year += number;
            break;
        // Set hour
        case 7:
            timedate->hour += number * 10;
            break;
        case 8:
            timedate->hour += number;
            break;
        // Set minute
        case 9:
            timedate->minute += number * 10;
            break;
        case 10:
            timedate->minute += number;
            break;
    }
}
#endif

static bool _ui_freq_check_limits(freq_t freq)
{
    bool valid = false;
    const hwInfo_t* hwinfo = platform_getHwInfo();
    if(hwinfo->vhf_band)
    {
        // hwInfo_t frequencies are in MHz
        if(freq >= (hwinfo->vhf_minFreq * 1000000) &&
           freq <= (hwinfo->vhf_maxFreq * 1000000))
        valid = true;
    }
    if(hwinfo->uhf_band)
    {
        // hwInfo_t frequencies are in MHz
        if(freq >= (hwinfo->uhf_minFreq * 1000000) &&
           freq <= (hwinfo->uhf_maxFreq * 1000000))
        valid = true;
    }
    return valid;
}

static bool _ui_channel_valid(channel_t* channel)
{
return _ui_freq_check_limits(channel->rx_frequency) &&
       _ui_freq_check_limits(channel->tx_frequency);
}

static bool _ui_drawDarkOverlay()
{
    color_t alpha_grey = {0, 0, 0, 255};
    point_t origin = {0, 0};
    gfx_drawRect(origin, CONFIG_SCREEN_WIDTH, CONFIG_SCREEN_HEIGHT, alpha_grey, true);
    return true;
}

static int _ui_fsm_loadChannel(int16_t channel_index, bool *sync_rtx)
{
    channel_t channel;
    int32_t selected_channel = channel_index;
    // If a bank is active, get index from current bank
    if(state.bank_enabled)
    {
        bankHdr_t bank = { 0 };
        cps_readBankHeader(&bank, state.bank);
        if((channel_index < 0) || (channel_index >= bank.ch_count))
            return -1;
        channel_index = cps_readBankData(state.bank, channel_index);
    }

    int result = cps_readChannel(&channel, channel_index);
    // Read successful and channel is valid
    if((result != -1) && _ui_channel_valid(&channel))
    {
        // Set new channel index
        state.channel_index = selected_channel;
        // Copy channel read to state
        state.channel = channel;
        *sync_rtx = true;
    }

    return result;
}

static void _ui_fsm_confirmVFOInput(bool *sync_rtx)
{
    vp_flush();
    // Switch to TX input
    if(ui_state.input_set == SET_RX)
    {
        ui_state.input_set = SET_TX;
        // Reset input position
        ui_state.input_position = 0;
        // announce the rx frequency just confirmed with Enter.
        vp_queueFrequency(ui_state.new_rx_frequency);
        // defer playing till the end.
        // indicate that the user has moved to the tx freq field.
        vp_announceInputReceiveOrTransmit(true, vpqDefault);
    }
    else if(ui_state.input_set == SET_TX)
    {
        // Save new frequency setting
        // If TX frequency was not set, TX = RX
        if(ui_state.new_tx_frequency == 0)
        {
            ui_state.new_tx_frequency = ui_state.new_rx_frequency;
        }
        // Apply new frequencies if they are valid
        if(_ui_freq_check_limits(ui_state.new_rx_frequency) &&
           _ui_freq_check_limits(ui_state.new_tx_frequency))
        {
            state.channel.rx_frequency = ui_state.new_rx_frequency;
            state.channel.tx_frequency = ui_state.new_tx_frequency;
            *sync_rtx = true;
            // force init to clear any prompts in progress.
            // defer play because play is called at the end of the function
            //due to above freq queuing.
            vp_announceFrequencies(state.channel.rx_frequency,
                                   state.channel.tx_frequency, vpqInit);
        }
        else
        {
            vp_announceError(vpqInit);
        }

        state.ui_screen = MAIN_VFO;
    }

    vp_play();
}

static void _ui_fsm_insertVFONumber(kbd_msg_t msg, bool *sync_rtx)
{
    // Advance input position
    ui_state.input_position += 1;
    // clear any prompts in progress.
    vp_flush();
    // Save pressed number to calculate frequency and show in GUI
    ui_state.input_number = input_getPressedNumber(msg);
    // queue the digit just pressed.
    vp_queueInteger(ui_state.input_number);
    // queue  point if user has entered three digits.
    if (ui_state.input_position == 3)
        vp_queuePrompt(PROMPT_POINT);

    if(ui_state.input_set == SET_RX)
    {
        if(ui_state.input_position == 1)
            ui_state.new_rx_frequency = 0;
        // Calculate portion of the new RX frequency
        ui_state.new_rx_frequency = _ui_freq_add_digit(ui_state.new_rx_frequency,
                                                       ui_state.input_position,
                                                       ui_state.input_number);
        if(ui_state.input_position >= FREQ_DIGITS)
        {// queue the rx freq just completed.
            vp_queueFrequency(ui_state.new_rx_frequency);
            /// now queue tx as user has changed fields.
            vp_queuePrompt(PROMPT_TRANSMIT);
            // Switch to TX input
            ui_state.input_set = SET_TX;
            // Reset input position
            ui_state.input_position = 0;
            // Reset TX frequency
            ui_state.new_tx_frequency = 0;
        }
    }
    else if(ui_state.input_set == SET_TX)
    {
        if(ui_state.input_position == 1)
            ui_state.new_tx_frequency = 0;
        // Calculate portion of the new TX frequency
        ui_state.new_tx_frequency = _ui_freq_add_digit(ui_state.new_tx_frequency,
                                                       ui_state.input_position,
                                                       ui_state.input_number);
        if(ui_state.input_position >= FREQ_DIGITS)
        {
            // Save both inserted frequencies
            if(_ui_freq_check_limits(ui_state.new_rx_frequency) &&
               _ui_freq_check_limits(ui_state.new_tx_frequency))
            {
                state.channel.rx_frequency = ui_state.new_rx_frequency;
                state.channel.tx_frequency = ui_state.new_tx_frequency;
                *sync_rtx = true;
                // play is called at end.
                vp_announceFrequencies(state.channel.rx_frequency,
                                       state.channel.tx_frequency, vpqInit);
            }

            state.ui_screen = MAIN_VFO;
        }
    }

    vp_play();
}

#ifdef CONFIG_SCREEN_BRIGHTNESS
static void _ui_changeBrightness(int variation)
{
    state.settings.brightness += variation;

    // Max value for brightness is 100, min value is set to 5 to avoid complete
    //  display shutdown.
    if(state.settings.brightness > 100) state.settings.brightness = 100;
    if(state.settings.brightness < 5)   state.settings.brightness = 5;

    display_setBacklightLevel(state.settings.brightness);
}
#endif

#ifdef CONFIG_SCREEN_CONTRAST
static void _ui_changeContrast(int variation)
{
    if(variation >= 0)
        state.settings.contrast =
        (255 - state.settings.contrast < variation) ? 255 : state.settings.contrast + variation;
    else
        state.settings.contrast =
        (state.settings.contrast < -variation) ? 0 : state.settings.contrast + variation;

    display_setContrast(state.settings.contrast);
}
#endif

static void _ui_changeTimer(int variation)
{
    if ((state.settings.display_timer == TIMER_OFF && variation < 0) ||
        (state.settings.display_timer == TIMER_1H && variation > 0))
    {
        return;
    }

    state.settings.display_timer += variation;
}

static void _ui_changeMacroLatch(bool newVal)
{
    state.settings.macroMenuLatch = newVal ? 1 : 0;
    vp_announceSettingsOnOffToggle(&currentLanguage->macroLatching,
                                   vp_getVoiceLevelQueueFlags(),
                                   state.settings.macroMenuLatch);
}

#ifdef CONFIG_M17
static inline void _ui_changeM17Can(int variation)
{
    uint8_t can = state.settings.m17_can;
    state.settings.m17_can = (can + variation) % 16;
}
#endif

static void _ui_changeVoiceLevel(int variation)
{
    if ((state.settings.vpLevel == vpNone && variation < 0) ||
        (state.settings.vpLevel == vpHigh && variation > 0))
        {
            return;
        }

    state.settings.vpLevel += variation;

    // Force these flags to ensure the changes are spoken for levels 1 through 3.
    enum vpQueueFlags flags = vpqInit
                         | vpqAddSeparatingSilence
                         | vpqPlayImmediately;

    if (!vp_isPlaying())
    {
        flags |= vpqIncludeDescriptions;
    }

    vp_announceSettingsVoiceLevel(flags);
}

static void _ui_changePhoneticSpell(bool newVal)
{
    state.settings.vpPhoneticSpell = newVal ? 1 : 0;

    vp_announceSettingsOnOffToggle(&currentLanguage->phonetic,
                                   vp_getVoiceLevelQueueFlags(),
                                   state.settings.vpPhoneticSpell);
}

bool _ui_checkStandby(long long time_since_last_event)
{
    if (standby)
    {
        return false;
    }

    switch (state.settings.display_timer)
    {
        case TIMER_OFF:
            return false;
        case TIMER_5S:
        case TIMER_10S:
        case TIMER_15S:
        case TIMER_20S:
        case TIMER_25S:
        case TIMER_30S:
            return time_since_last_event >= (5000 * state.settings.display_timer);
        case TIMER_1M:
        case TIMER_2M:
        case TIMER_3M:
        case TIMER_4M:
        case TIMER_5M:
            return time_since_last_event >=
                (60000 * (state.settings.display_timer - (TIMER_1M - 1)));
        case TIMER_15M:
        case TIMER_30M:
        case TIMER_45M:
            return time_since_last_event >=
                (60000 * 15 * (state.settings.display_timer - (TIMER_15M - 1)));
        case TIMER_1H:
            return time_since_last_event >= 60 * 60 * 1000;
    }

    // unreachable code
    return false;
}

static void _ui_enterStandby()
{
    if(standby)
        return;

    standby = true;
    redraw_needed = false;
    display_setBacklightLevel(state.settings.display_dim);
}

static void _ui_swapVfo(bool *sync_rtx)
{
    channel_t tmp = state.channel;
    state.channel = state.vfo_b;
    state.vfo_b   = tmp;
    state.active_vfo ^= 1u;
    state.monitor_en = false;
    *sync_rtx = true;
    vp_beep(BEEP_KEY_GENERIC, SHORT_BEEP);
}

static void _ui_loadReflectorPreset(uint8_t idx)
{
    if (ui_state.refl_is_dstar) {
        size_t cnt = refl_getDstarPresetCount();
        if (cnt == 0u) return;
        ui_state.refl_preset = (uint8_t)(idx % cnt);
        const reflPreset_t *p = refl_getDstarPreset(ui_state.refl_preset);
        if (p != NULL) {
            if (strcmp(p->prefix, "XRF") == 0) ui_state.refl_prefix = DSTAR_PFX_XRF;
            else if (strcmp(p->prefix, "DCS") == 0) ui_state.refl_prefix = DSTAR_PFX_DCS;
            else if (strcmp(p->prefix, "XLX") == 0) ui_state.refl_prefix = DSTAR_PFX_XLX;
            else ui_state.refl_prefix = DSTAR_PFX_REF;
            ui_state.refl_num = p->number;
            ui_state.refl_mod = p->module;
        }
    } else {
        size_t cnt = refl_getM17PresetCount();
        if (cnt == 0u) return;
        ui_state.refl_preset = (uint8_t)(idx % cnt);
        const reflPreset_t *p = refl_getM17Preset(ui_state.refl_preset);
        if (p != NULL) {
            strncpy(ui_state.refl_code, p->prefix, 3);
            ui_state.refl_code[3] = '\0';
            ui_state.refl_mod = p->module;
        }
    }
}

static void _ui_openReflectorMenu(bool isDstar)
{
    ui_state.refl_is_dstar = isDstar;
    ui_state.refl_action   = REFL_ACT_LINK;
    if (ui_state.refl_mod < 'A' || ui_state.refl_mod > 'Z')
        ui_state.refl_mod = 'C';
    if (ui_state.refl_code[0] == '\0')
        strcpy(ui_state.refl_code, "ARG");
    _ui_loadReflectorPreset(ui_state.refl_preset);
    ui_state.menu_selected = 0;
    ui_state.edit_mode = false;
    state.ui_screen = MENU_REFLECTOR;
}

static void _ui_applyReflectorCommand(bool *sync_rtx)
{
    reflAction_t act = (reflAction_t)ui_state.refl_action;
    if (ui_state.refl_is_dstar) {
        char cmd[9] = { 0 };
        char lbl[9] = { 0 };
        refl_formatDstarUrcall(cmd, (dstarPrefix_t)ui_state.refl_prefix,
                               ui_state.refl_num, ui_state.refl_mod, act);
        refl_formatDstarLabel(lbl, (dstarPrefix_t)ui_state.refl_prefix,
                              ui_state.refl_num, ui_state.refl_mod);
        strncpy(state.settings.dstar_urcall, cmd, 8);
        state.settings.dstar_urcall[8] = '\0';
        if (act != REFL_ACT_CQ) {
            refl_armDstarCommand(cmd, (act == REFL_ACT_LINK) ? lbl : "",
                                 (act == REFL_ACT_UNLINK));
        }
    } else {
        char cmd[10] = { 0 };
        char lbl[10] = { 0 };
        refl_formatM17Dest(cmd, ui_state.refl_code, ui_state.refl_mod, act);
        refl_formatM17Label(lbl, ui_state.refl_code, ui_state.refl_mod);
        strncpy(state.settings.m17_dest, cmd, 9);
        state.settings.m17_dest[9] = '\0';
        if (act != REFL_ACT_CQ) {
            refl_armM17Command(cmd, (act == REFL_ACT_LINK) ? lbl : "",
                               (act == REFL_ACT_UNLINK));
        }
    }
    *sync_rtx = true;
    state.txDisable = false;
    macro_menu = false;
    macro_latched = false;
    state.ui_screen = MAIN_VFO;
    vp_beep(BEEP_KEY_GENERIC, SHORT_BEEP);
}

static void _ui_quickReflectorAction(reflAction_t act, bool *sync_rtx)
{
    bool isDstar = (state.channel.mode == OPMODE_DSTAR);
    ui_state.refl_is_dstar = isDstar;
    ui_state.refl_action   = (uint8_t)act;
    _ui_applyReflectorCommand(sync_rtx);
}

static char _ui_keyToDtmfChar(keyboard_t keys)
{
    if (keys & KEY_0)    return '0';
    if (keys & KEY_1)    return '1';
    if (keys & KEY_2)    return '2';
    if (keys & KEY_3)    return '3';
    if (keys & KEY_4)    return '4';
    if (keys & KEY_5)    return '5';
    if (keys & KEY_6)    return '6';
    if (keys & KEY_7)    return '7';
    if (keys & KEY_8)    return '8';
    if (keys & KEY_9)    return '9';
    if (keys & KEY_STAR) return '*';
    if (keys & KEY_HASH) return '#';
    return 0;
}

static bool _ui_exitStandby(long long now)
{
    last_event_tick = now;

    if(!standby)
        return false;

    standby = false;
    redraw_needed = true;
    display_setBacklightLevel(state.settings.brightness);

    return true;
}

// TODO: find a better home for this function
int _ui_handleToneSelectScroll(bool direction_up)
{
    bool tone_tx_enable = state.channel.fm.txToneEn;
    bool tone_rx_enable = state.channel.fm.rxToneEn;
    uint8_t tone_flags = tone_tx_enable << 1 | tone_rx_enable;

    if(direction_up)
        tone_flags++;
    else
        tone_flags--;

    tone_flags %= 4;
    tone_tx_enable = tone_flags >> 1;
    tone_rx_enable = tone_flags & 1;
    state.channel.fm.txToneEn = tone_tx_enable;
    state.channel.fm.rxToneEn = tone_rx_enable;

    return 1;
}

// Cycle through radio modes: FM -> M17 -> DSTAR -> FM
static void _ui_nextRadioMode()
{
    static const uint8_t modes[] =
    {
        OPMODE_FM,
#ifdef CONFIG_M17
        OPMODE_M17,
#endif
#ifdef CONFIG_DSTAR
        OPMODE_DSTAR,
#endif
    };

    uint8_t next = OPMODE_FM;
    for (size_t i = 0; i + 1 < sizeof(modes); i++)
    {
        if (state.channel.mode == modes[i])
            next = modes[i + 1];
    }
    state.channel.mode = next;
}

// Go to the next or to the previous power step, wrapping around
static void _ui_stepPower(int direction)
{
    static const uint32_t steps[] =
    {
        50u, 100u, 250u, 500u, 1000u, 2500u, 5000u, 8000u, 10000u
    };
    const size_t num = sizeof(steps) / sizeof(steps[0]);

    // First step not lower than the current power
    size_t idx = 0;
    while ((idx < num - 1) && (steps[idx] < state.channel.power))
        idx++;

    if (direction < 0)
        idx = (idx + num - 1) % num;
    else if (steps[idx] <= state.channel.power)
        idx = (idx + 1) % num;

    state.channel.power = steps[idx];
}

#if CONFIG_SCREEN_HEIGHT >= 300
// Change the value that the quick menu has under the knob
static void _ui_quickAdjust(int direction, bool *sync_rtx)
{
    switch (ui_state.quick_focus)
    {
        case QUICK_POWER:
            _ui_stepPower(direction);
            break;
        case QUICK_TONE:
        {
            int tone = state.channel.fm.txTone + CTCSS_FREQ_NUM + direction;
            state.channel.fm.txTone = tone % CTCSS_FREQ_NUM;
            state.channel.fm.rxTone = state.channel.fm.txTone;
            break;
        }
#ifdef CONFIG_SCREEN_BRIGHTNESS
        case QUICK_BRIGHTNESS:
            _ui_changeBrightness(direction * 5);
            return;
#endif
        default:
        {
            int level = state.settings.sqlLevel + direction;
            if ((level < 0) || (level > 15))
                return;
            state.settings.sqlLevel = level;
            break;
        }
    }

    *sync_rtx = true;
}

static void _ui_fsm_menuMacro(kbd_msg_t msg, bool *sync_rtx)
{
    const bool fm = (state.channel.mode == OPMODE_FM);

    if (msg.keys & KEY_1)
    {
        _ui_nextRadioMode();
        // The other modes have no tone
        if (ui_state.quick_focus == QUICK_TONE)
            ui_state.quick_focus = QUICK_SQUELCH;
        *sync_rtx = true;
    }
    else if (msg.keys & KEY_2)
    {
        ui_state.quick_focus = QUICK_POWER;
        _ui_stepPower(+1);
        *sync_rtx = true;
    }
    else if (msg.keys & KEY_3)
    {
        if (!fm)
        {
            _ui_quickReflectorAction(REFL_ACT_UNLINK, sync_rtx);
            return;
        }
        ui_state.quick_focus = QUICK_TONE;
        // Off, both ways, transmission only, reception only
        _ui_handleToneSelectScroll(false);
        *sync_rtx = true;
    }
    else if (msg.keys & KEY_4)
    {
        if (!fm)
        {
            _ui_quickReflectorAction(REFL_ACT_INFO, sync_rtx);
            return;
        }
        state.channel.bandwidth = (state.channel.bandwidth + 1) % 2;
        *sync_rtx = true;
    }
    else if (msg.keys & KEY_5)
    {
        state.settings.dual_watch = !state.settings.dual_watch;
        *sync_rtx = true;
    }
    else if ((msg.keys & KEY_7) && !fm)
    {
        macro_menu = false;
        macro_latched = false;
        _ui_openReflectorMenu(state.channel.mode == OPMODE_DSTAR);
        return;
    }
    else if (msg.keys & KEY_8)
    {
        rtx_requestAprsBeacon();
        macro_menu = false;
        macro_latched = false;
    }
    else if (msg.keys & KEY_9)
    {
        ui_state.input_locked = !ui_state.input_locked;
    }
#ifdef CONFIG_SCREEN_BRIGHTNESS
    else if (msg.keys & KEY_STAR)
    {
        ui_state.quick_focus = QUICK_BRIGHTNESS;
        // From full brightness start again from 20, still readable
        _ui_changeBrightness((state.settings.brightness >= 100) ? -80 : +10);
    }
#endif
    else if (msg.keys & KEY_0)
    {
        ui_state.quick_focus = QUICK_SQUELCH;
        state.settings.sqlLevel = (state.settings.sqlLevel + 1) % 16;
        *sync_rtx = true;
    }
    else if (msg.keys & (KEY_LEFT | KEY_DOWN | KNOB_LEFT))
    {
        _ui_quickAdjust(-1, sync_rtx);
        return;
    }
    else if (msg.keys & (KEY_RIGHT | KEY_UP | KNOB_RIGHT))
    {
        _ui_quickAdjust(+1, sync_rtx);
        return;
    }
    else
    {
        return;
    }

    vp_beep(BEEP_KEY_GENERIC, SHORT_BEEP);
}
#else
static void _ui_fsm_menuMacro(kbd_msg_t msg, bool *sync_rtx)
{
    // If there is no keyboard left and right select the menu entry to edit
#if defined(CONFIG_UI_NO_KEYBOARD)
    if (msg.keys & KNOB_LEFT)
    {
        ui_state.macro_menu_selected--;
        ui_state.macro_menu_selected += 9;
        ui_state.macro_menu_selected %= 9;
    }
    if (msg.keys & KNOB_RIGHT)
    {
        ui_state.macro_menu_selected++;
        ui_state.macro_menu_selected %= 9;
    }
    if ((msg.keys & KEY_ENTER) && !msg.long_press)
        ui_state.input_number = ui_state.macro_menu_selected + 1;
    else
        ui_state.input_number = 0;
#else // CONFIG_UI_NO_KEYBOARD
    ui_state.input_number = input_getPressedNumber(msg);
#endif // CONFIG_UI_NO_KEYBOARD
    // CTCSS Encode/Decode Selection
    enum vpQueueFlags queueFlags = vp_getVoiceLevelQueueFlags();

    switch(ui_state.input_number)
    {
        case 1:
            if(state.channel.mode == OPMODE_FM)
            {
                _ui_handleToneSelectScroll(true);
                *sync_rtx                 = true;
                vp_announceCTCSS(
                    state.channel.fm.rxToneEn, state.channel.fm.rxTone,
                    state.channel.fm.txToneEn, state.channel.fm.txTone,
                    queueFlags | vpqIncludeDescriptions);
            }
            else
            {
                macro_menu = false;
                macro_latched = false;
                _ui_openReflectorMenu(state.channel.mode == OPMODE_DSTAR);
                return;
            }
            break;
        case 2:
            if (state.channel.mode == OPMODE_FM)
            {
                if (state.channel.fm.txTone == 0)
                {
                    state.channel.fm.txTone = CTCSS_FREQ_NUM-1;
                }
                else
                {
                    state.channel.fm.txTone--;
                }

                state.channel.fm.txTone %= CTCSS_FREQ_NUM;
                state.channel.fm.rxTone = state.channel.fm.txTone;
                *sync_rtx = true;
                vp_announceCTCSS(state.channel.fm.rxToneEn,
                                 state.channel.fm.rxTone,
                                 state.channel.fm.txToneEn,
                                 state.channel.fm.txTone,
                                 queueFlags);
            }
            else
            {
                _ui_quickReflectorAction(REFL_ACT_UNLINK, sync_rtx);
                return;
            }
            break;

        case 3:
            if(state.channel.mode == OPMODE_FM)
            {
                state.channel.fm.txTone++;
                state.channel.fm.txTone %= CTCSS_FREQ_NUM;
                state.channel.fm.rxTone = state.channel.fm.txTone;
                *sync_rtx = true;
                vp_announceCTCSS(state.channel.fm.rxToneEn,
                                 state.channel.fm.rxTone,
                                 state.channel.fm.txToneEn,
                                 state.channel.fm.txTone,
                                 queueFlags |vpqIncludeDescriptions);
            }
            else
            {
                _ui_quickReflectorAction(REFL_ACT_INFO, sync_rtx);
                return;
            }
            break;
        case 4:
            if(state.channel.mode == OPMODE_FM)
            {
                state.channel.bandwidth++;
                state.channel.bandwidth %= 2;
                *sync_rtx = true;
                vp_announceBandwidth(state.channel.bandwidth, queueFlags);
            }
            else
            {
                state.settings.dual_watch = !state.settings.dual_watch;
                *sync_rtx = true;
                vp_beep(BEEP_KEY_GENERIC, SHORT_BEEP);
            }
            break;
        case 5:
            _ui_nextRadioMode();
            *sync_rtx = true;
            vp_announceRadioMode(state.channel.mode, queueFlags);
            break;
        case 6:
            _ui_stepPower(+1);
            *sync_rtx = true;
            vp_announcePower(state.channel.power, queueFlags);
            break;
#ifdef CONFIG_SCREEN_BRIGHTNESS
        case 7:
            _ui_changeBrightness(-5);
            vp_announceSettingsInt(&currentLanguage->brightness, queueFlags,
                                   state.settings.brightness);
            break;
        case 8:
            _ui_changeBrightness(+5);
            vp_announceSettingsInt(&currentLanguage->brightness, queueFlags,
                                   state.settings.brightness);
            break;
#endif
        case 9:
            if (!ui_state.input_locked)
                ui_state.input_locked = true;
            else
                ui_state.input_locked = false;
            break;
    }

    if (msg.keys & KEY_0)
    {
        state.settings.dual_watch = !state.settings.dual_watch;
        *sync_rtx = true;
        vp_beep(BEEP_KEY_GENERIC, SHORT_BEEP);
    }
    else if (msg.keys & KEY_STAR)
    {
        rtx_requestAprsBeacon();
        macro_menu = false;
        macro_latched = false;
        vp_beep(BEEP_KEY_GENERIC, SHORT_BEEP);
        return;
    }

#if defined(PLATFORM_TTWRPLUS)
    if(msg.keys & KEY_VOLDOWN)
#else
    if(msg.keys & KEY_LEFT || msg.keys & KEY_DOWN || msg.keys & KNOB_LEFT)
#endif // PLATFORM_TTWRPLUS
    {
#ifdef CONFIG_KNOB_ABSOLUTE // If the radio has an absolute position knob
        state.settings.sqlLevel = platform_getChSelector() - 1;
#endif // CONFIG_KNOB_ABSOLUTE
        if(state.settings.sqlLevel > 0)
        {
            state.settings.sqlLevel -= 1;
            *sync_rtx = true;
            vp_announceSquelch(state.settings.sqlLevel, queueFlags);
        }
    }

#if defined(PLATFORM_TTWRPLUS)
    else if(msg.keys & KEY_VOLUP)
#else
    else if(msg.keys & KEY_RIGHT || msg.keys & KEY_UP || msg.keys & KNOB_RIGHT)
#endif // PLATFORM_TTWRPLUS
    {
#ifdef CONFIG_KNOB_ABSOLUTE
        state.settings.sqlLevel = platform_getChSelector() - 1;
#endif
        if(state.settings.sqlLevel < 15)
        {
            state.settings.sqlLevel += 1;
            *sync_rtx = true;
            vp_announceSquelch(state.settings.sqlLevel, queueFlags);
        }
    }
}
#endif // CONFIG_SCREEN_HEIGHT

static void _ui_menuUp(uint8_t menu_entries)
{
    if(ui_state.menu_selected > 0)
        ui_state.menu_selected -= 1;
    else
        ui_state.menu_selected = menu_entries - 1;
    vp_playMenuBeepIfNeeded(ui_state.menu_selected==0);
}

static void _ui_menuDown(uint8_t menu_entries)
{
    if(ui_state.menu_selected < menu_entries - 1)
        ui_state.menu_selected += 1;
    else
        ui_state.menu_selected = 0;
    vp_playMenuBeepIfNeeded(ui_state.menu_selected==0);
}

static uint8_t _ui_getRadioPageSize(uint8_t screen)
{
    switch(screen)
    {
        case SETTINGS_TX:    return sizeof(tx_page);
        case SETTINGS_AUDIO: return sizeof(audio_page);
        default:             return sizeof(radio_page);
    }
}

int _ui_getRadioItem(uint8_t screen, uint8_t index)
{
    if(index >= _ui_getRadioPageSize(screen))
        return -1;

    switch(screen)
    {
        case SETTINGS_TX:    return tx_page[index];
        case SETTINGS_AUDIO: return audio_page[index];
        default:             return radio_page[index];
    }
}

// Where a parent menu keeps its selected entry, NULL for the other screens
static uint8_t *_ui_getMenuPosition(uint8_t screen)
{
    switch(screen)
    {
        case MENU_TOP:        return &ui_state.menu_position[POS_TOP];
        case MENU_SETTINGS:   return &ui_state.menu_position[POS_SETTINGS];
        case SETTINGS_MODES:  return &ui_state.menu_position[POS_MODES];
        case SETTINGS_GPS:    return &ui_state.menu_position[POS_GPS];
        case SETTINGS_SYSTEM: return &ui_state.menu_position[POS_SYSTEM];
        default:              return NULL;
    }
}

// Open a screen from a parent menu, which will be found as it was left
static void _ui_menuEnter(uint8_t next_state)
{
    uint8_t *position = _ui_getMenuPosition(state.ui_screen);
    if(position != NULL)
        *position = ui_state.menu_selected;

    state.ui_screen = next_state;
    ui_state.menu_selected = 0;
}

static void _ui_menuBack(uint8_t prev_state)
{
    if(ui_state.edit_mode)
    {
        ui_state.edit_mode = false;
    }
    else
    {
        // Return to previous menu
        state.ui_screen = prev_state;
        // Reset menu selection, or select again the entry of the parent menu
        uint8_t *position = _ui_getMenuPosition(prev_state);
        ui_state.menu_selected = (position != NULL) ? *position : 0;
        vp_playMenuBeepIfNeeded(true);
    }
}

static void _ui_textInputReset(char *buf, size_t bufSize)
{
    ui_state.input_number = 0;
    ui_state.input_position = 0;
    ui_state.input_set = 0;
    ui_state.last_keypress = 0;
    memset(buf, 0, bufSize);
    buf[0] = '_';
}

static void _ui_textInputKeypad(char *buf, uint8_t max_len, kbd_msg_t msg,
                         bool callsign)
{
    long long now = getTick();
    // Get currently pressed number key
    uint8_t num_key = input_getPressedChar(msg);

    bool key_timeout = ((now - ui_state.last_keypress) >= input_longPressTimeout);
    bool same_key = ui_state.input_number == num_key;
    // Get number of symbols related to currently pressed key
    uint8_t num_symbols = 0;
    if(callsign)
    {
        num_symbols = strlen(symbols_ITU_T_E161_callsign[num_key]);
        if(num_symbols == 0)
            return;
    }
    else
        num_symbols = strlen(symbols_ITU_T_E161[num_key]);

    // Return if max length is reached or finished editing last character
    if((ui_state.input_position >= max_len) || ((ui_state.input_position == (max_len-1)) && (key_timeout || !same_key)))
        return;

    // Skip keypad logic for first keypress
    if(ui_state.last_keypress != 0)
    {
        // Same key pressed and timeout not expired: cycle over chars of current key
        if(same_key && !key_timeout)
        {
            ui_state.input_set = (ui_state.input_set + 1) % num_symbols;
        }
        // Different key pressed: save current char and change key
        else
        {
            ui_state.input_position += 1;
            ui_state.input_set = 0;
        }
    }
    // Show current character on buffer
    if(callsign)
        buf[ui_state.input_position] = symbols_ITU_T_E161_callsign[num_key][ui_state.input_set];
    else
    {
        buf[ui_state.input_position] = symbols_ITU_T_E161[num_key][ui_state.input_set];
    }
    // Announce the character
    vp_announceInputChar(buf[ui_state.input_position]);
    // Update reference values
    ui_state.input_number = num_key;
    ui_state.last_keypress = now;
}

static void _ui_textInputConfirm(char *buf)
{
    buf[ui_state.input_position + 1] = '\0';
}

static void _ui_textInputDel(char *buf)
{
    // announce the char about to be backspaced.
    // Note this assumes editing callsign.
    // If we edit a different buffer which allows the underline char, we may
    // not want to exclude it, but when editing callsign, we do not want to say
    // underline since it means the field is empty.
    if(buf[ui_state.input_position]
    && buf[ui_state.input_position]!='_')
        vp_announceInputChar(buf[ui_state.input_position]);

    buf[ui_state.input_position] = '\0';
    // Move back input cursor
    if(ui_state.input_position > 0)
    {
        ui_state.input_position--;
    // If we deleted the initial character, reset starting condition
    }
    else
        ui_state.last_keypress = 0;
    ui_state.input_set = 0;
}

static void _ui_numberInputKeypad(uint32_t *num, kbd_msg_t msg)
{
    long long now = getTick();

#ifdef CONFIG_UI_NO_KEYBOARD
    // If knob is turned, increment or Decrement
    if (msg.keys & KNOB_LEFT)
    {
        *num = *num + 1;
        if (*num % 10 == 0)
            *num = *num - 10;
    }

    if (msg.keys & KNOB_RIGHT)
    {
        if (*num == 0)
            *num = 9;
        else
        {
            *num = *num - 1;
            if (*num % 10 == 9)
                *num = *num + 10;
        }
    }

    // If enter is pressed, advance to the next digit
    if (msg.keys & KEY_ENTER)
    {
        uint32_t tmp = 0;
        if (!__builtin_mul_overflow(*num, 10, &tmp))
            *num = tmp;
    }

    // Announce the character
    vp_announceInputChar('0' + *num % 10);

    // Update reference values
    ui_state.input_number = *num % 10;
#else
    // Get currently pressed number key
    uint8_t num_key = input_getPressedNumber(msg);

    uint32_t tmp = 0;

    // Add a another digit onto the offset only if
    // it won't cause an overflow
    if (__builtin_mul_overflow(*num, 10, &tmp) ||
        __builtin_add_overflow(tmp, num_key, &tmp))
        return;

    *num = tmp;

    // Announce the character
    vp_announceInputChar('0' + num_key);

    // Update reference values
    ui_state.input_number = num_key;
#endif

    ui_state.last_keypress = now;
}

static void _ui_numberInputDel(uint32_t *num)
{
    // announce the digit about to be backspaced.
    vp_announceInputChar('0' + *num % 10);

    // Move back input cursor
    if(ui_state.input_position > 0)
        ui_state.input_position--;
    else
        ui_state.last_keypress = 0;

    ui_state.input_set = 0;
}

void ui_init()
{
    last_event_tick = getTick();
    redraw_needed = true;
    pthread_mutex_lock(&evQueue_mtx);
    evQueue_rdPos = 0;
    evQueue_wrPos = 0;
    evQueue_statusPending = false;
    pthread_mutex_unlock(&evQueue_mtx);
    _ui_calculateLayout(&layout);
    layout_ready = true;
    // Initialize struct ui_state to all zeroes
    // This syntax is called compound literal
    // https://stackoverflow.com/questions/6891720/initialize-reset-struct-to-zero-null
    ui_state = (const struct ui_state_t){ 0 };
}

void ui_drawSplashScreen()
{
    gfx_clearScreen();

    #if CONFIG_SCREEN_HEIGHT > 64
    static const point_t    logo_orig = {0, (CONFIG_SCREEN_HEIGHT / 2) - 6};
    static const point_t    call_orig = {0, CONFIG_SCREEN_HEIGHT - 8};
    static const fontSize_t logo_font = FONT_SIZE_12PT;
    static const fontSize_t call_font = FONT_SIZE_8PT;
    #else
    static const point_t    logo_orig = {0, 19};
    static const point_t    call_orig = {0, CONFIG_SCREEN_HEIGHT - 8};
    static const fontSize_t logo_font = FONT_SIZE_8PT;
    static const fontSize_t call_font = FONT_SIZE_6PT;
    #endif

    gfx_print(logo_orig, logo_font, TEXT_ALIGN_CENTER, yellow_fab413, "O P N\nR T X");
    gfx_print(call_orig, call_font, TEXT_ALIGN_CENTER, color_white, state.settings.callsign);

    vp_announceSplashScreen();
}

void ui_saveState()
{
    last_state = state;
}

#ifdef CONFIG_GPS
static uint16_t priorGPSSpeed = 0;
static int16_t  priorGPSAltitude = 0;
static int16_t  priorGPSDirection = 500; // impossible value init.
static uint8_t  priorGPSFixQuality= 0;
static uint8_t  priorGPSFixType = 0;
static uint8_t  priorSatellitesInView = 0;
static uint32_t vpGPSLastUpdate = 0;

static enum vpGPSInfoFlags GetGPSDirectionOrSpeedChanged()
{
    if (!state.settings.gps_enabled)
        return vpGPSNone;

    uint32_t now = getTick();
    if (now - vpGPSLastUpdate < 8000)
        return vpGPSNone;

    enum vpGPSInfoFlags whatChanged = vpGPSNone;

    if (state.gps_data.fix_quality != priorGPSFixQuality)
    {
        whatChanged |= vpGPSFixQuality;
        priorGPSFixQuality= state.gps_data.fix_quality;
    }

    if (state.gps_data.fix_type != priorGPSFixType)
    {
        whatChanged |= vpGPSFixType;
        priorGPSFixType = state.gps_data.fix_type;
    }

    if (state.gps_data.speed != priorGPSSpeed)
    {
        whatChanged |= vpGPSSpeed;
        priorGPSSpeed = state.gps_data.speed;
    }

    if (state.gps_data.altitude != priorGPSAltitude)
    {
        whatChanged |= vpGPSAltitude;
        priorGPSAltitude = state.gps_data.altitude;
    }

    if (state.gps_data.tmg_true != priorGPSDirection)
    {
        whatChanged |= vpGPSDirection;
        priorGPSDirection = state.gps_data.tmg_true;
    }

    if (state.gps_data.satellites_in_view != priorSatellitesInView)
    {
        whatChanged |= vpGPSSatCount;
        priorSatellitesInView = state.gps_data.satellites_in_view;
    }

    if (whatChanged)
        vpGPSLastUpdate=now;

    return whatChanged;
}
#endif // CONFIG_GPS

void ui_updateFSM(bool *sync_rtx)
{
    // Check and pop one event atomically under evQueue_mtx
    pthread_mutex_lock(&evQueue_mtx);
    if(evQueue_wrPos == evQueue_rdPos)
    {
        pthread_mutex_unlock(&evQueue_mtx);
        return;
    }

    uint8_t newTail = (evQueue_rdPos + 1) % MAX_NUM_EVENTS;
    event_t event   = evQueue[evQueue_rdPos];
    evQueue_rdPos   = newTail;
    if(event.type == EVENT_STATUS)
        evQueue_statusPending = false;
    pthread_mutex_unlock(&evQueue_mtx);

    // There is some event to process, we need an UI redraw.
    // UI redraw request is cancelled if we're in standby mode, unless the screen
    // is only dimmed: it can still be read and it must not show old data.
    redraw_needed = true;
    if(standby && (state.settings.display_dim == 0)) redraw_needed = false;

    // Check if battery has enough charge to operate.
    // Check is skipped if there is an ongoing transmission, since the voltage
    // drop caused by the RF PA power absorption causes spurious triggers of
    // the low battery alert.
    bool txOngoing = platform_getPttStatus();
#if !defined(PLATFORM_TTWRPLUS)
    if ((!state.emergency) && (!txOngoing) && (state.charge <= 0))
    {
        state.ui_screen = LOW_BAT;
        if(event.type == EVENT_KBD && event.payload)
        {
            state.ui_screen = MAIN_VFO;
            state.emergency = true;
        }
        return;
    }
#endif // PLATFORM_TTWRPLUS

    // Unlatch and exit from macro menu on PTT press
    if(macro_latched && txOngoing)
    {
        macro_latched = false;
        macro_menu = false;
    }

    long long now = getTick();
    // Process pressed keys
    if(event.type == EVENT_KBD)
    {
        kbd_msg_t msg;
        msg.value = event.payload;
        bool f1Handled = false;
        enum vpQueueFlags queueFlags = vp_getVoiceLevelQueueFlags();
        // If we get out of standby, we ignore the kbd event
        // unless it is the MONI key for the MACRO functions.
        // Key-release edges (keys == 0) never wake standby.
        if (msg.keys == 0)
        {
            if (standby)
                return;
        }
        else if (_ui_exitStandby(now) && !(msg.keys & KEY_MONI))
        {
            return;
        }
        // If MONI is pressed, activate MACRO functions
        bool moniPressed = msg.keys & KEY_MONI;
        if(moniPressed || macro_latched)
        {
            // The knob starts on the squelch each time the menu is opened
            if(!macro_menu)
                ui_state.quick_focus = QUICK_SQUELCH;
            macro_menu = true;

            if(state.settings.macroMenuLatch == 1)
            {
                // long press moni on its own latches function.
                if (moniPressed && msg.long_press && !macro_latched)
                {
                    macro_latched = true;
                    vp_beep(BEEP_FUNCTION_LATCH_ON, LONG_BEEP);
                }
                else if (moniPressed && macro_latched)
                {
                    macro_latched = false;
                    vp_beep(BEEP_FUNCTION_LATCH_OFF, LONG_BEEP);
                }
            }

            _ui_fsm_menuMacro(msg, sync_rtx);
            return;
        }
        else
        {
            macro_menu = false;
        }
#if defined(PLATFORM_TTWRPLUS)
        // T-TWR Plus has no KEY_MONI, using KEY_VOLDOWN long press instead
        if ((msg.keys & KEY_VOLDOWN) && msg.long_press)
        {
            macro_menu = true;
            macro_latched = true;
        }
#endif // PLA%FORM_TTWRPLUS

        if(state.tone_enabled && !(msg.keys & KEY_HASH))
        {
            state.tone_enabled = false;
            *sync_rtx = true;
        }

        /* DTMF keypad tones during live FM TX */
        if (txOngoing && state.channel.mode == OPMODE_FM)
        {
            char d = _ui_keyToDtmfChar(msg.keys);
            if (d != state.dtmf_tone)
            {
                state.dtmf_tone = d;
                *sync_rtx = true;
            }
            if (d != 0)
                return;
        }
        else if (state.dtmf_tone != 0)
        {
            state.dtmf_tone = 0;
            *sync_rtx = true;
        }

        int priorUIScreen = state.ui_screen;
        switch(state.ui_screen)
        {
            // VFO screen
            case MAIN_VFO:
            {
                // Enable Tx in MAIN_VFO mode
                if (state.txDisable)
                {
                    state.txDisable = false;
                    *sync_rtx = true;
                }

                // Break out of the FSM if the keypad is locked but allow the
                // use of the hash key in FM mode for the 1750Hz tone.
                bool skipLock =  (state.channel.mode == OPMODE_FM)
                              && (msg.keys == KEY_HASH);

                if ((ui_state.input_locked == true) && (skipLock == false))
                    break;

                if(ui_state.edit_mode)
                {
                    #ifdef CONFIG_M17
                    if(state.channel.mode == OPMODE_M17)
                    {
                        if(msg.keys & KEY_ENTER)
                        {
                            _ui_textInputConfirm(ui_state.new_callsign);
                            // Save selected dst ID and disable input mode
                            strncpy(state.settings.m17_dest, ui_state.new_callsign, 10);
                            ui_state.edit_mode = false;
                            *sync_rtx = true;
                            vp_announceM17Info(NULL,  ui_state.edit_mode,
                                               queueFlags);
                        }
                        else if(msg.keys & KEY_HASH)
                        {
                            // Save selected dst ID and disable input mode
                            strncpy(state.settings.m17_dest, "", 1);
                            ui_state.edit_mode = false;
                            *sync_rtx = true;
                            vp_announceM17Info(NULL,  ui_state.edit_mode,
                                               queueFlags);
                        }
                        else if(msg.keys & KEY_ESC)
                            // Discard selected dst ID and disable input mode
                            ui_state.edit_mode = false;
                        else if(msg.keys & KEY_UP || msg.keys & KEY_DOWN ||
                                msg.keys & KEY_LEFT || msg.keys & KEY_RIGHT)
                            _ui_textInputDel(ui_state.new_callsign);
                        else if(input_isCharPressed(msg))
                            _ui_textInputKeypad(ui_state.new_callsign, 9, msg, true);
                        break;
                    }
                    #endif
                }
                else
                {
                    if(msg.keys & KEY_ENTER)
                    {
                        // Save current main state
                        ui_state.last_main_state = state.ui_screen;
                        // Open Menu
                        state.ui_screen = MENU_TOP;
                        // The selected item will be announced when the item is first selected.
                    }
                    else if(msg.keys & KEY_ESC)
                    {
                        // Save VFO channel
                        state.vfo_channel = state.channel;
                        int result = _ui_fsm_loadChannel(state.channel_index, sync_rtx);
                        // Read successful and channel is valid
                        if(result != -1)
                        {
                            // Switch to MEM screen
                            state.ui_screen = MAIN_MEM;
                            // anounce the active channel name.
                            vp_announceChannelName(&state.channel,
                                                   state.channel_index,
                                                   queueFlags);
                        }
                    }
                    else if(msg.keys & KEY_HASH)
                    {
                        #if defined(CONFIG_M17) || defined(CONFIG_DSTAR)
                        if (state.channel.mode == OPMODE_DSTAR)
                        {
                            _ui_openReflectorMenu(true);
                        }
                        else if (state.channel.mode == OPMODE_M17)
                        {
                            if (msg.long_press)
                            {
                                // Long press #: free-text destination callsign input
                                ui_state.edit_mode = true;
                                _ui_textInputReset(ui_state.new_callsign,
                                        sizeof(ui_state.new_callsign));
                                vp_announceM17Info(NULL, ui_state.edit_mode,
                                                   queueFlags);
                            }
                            else
                            {
                                _ui_openReflectorMenu(false);
                            }
                        }
                        else
                        #endif
                        {
                            if(!state.tone_enabled)
                            {
                                state.tone_enabled = true;
                                *sync_rtx = true;
                            }
                        }
                    }
                    else if((msg.keys & KEY_STAR) && (state.channel.mode == OPMODE_FM))
                    {
                        state.monitor_en = !state.monitor_en;
                        *sync_rtx = true;
                        vp_beep(BEEP_KEY_GENERIC, SHORT_BEEP);
                    }
                    else if(msg.keys & KEY_UP || msg.keys & KNOB_RIGHT)
                    {
                        // Increment TX and RX frequency of 12.5KHz
                        if(_ui_freq_check_limits(state.channel.rx_frequency + freq_steps[state.step_index]) &&
                           _ui_freq_check_limits(state.channel.tx_frequency + freq_steps[state.step_index]))
                        {
                            state.channel.rx_frequency += freq_steps[state.step_index];
                            state.channel.tx_frequency += freq_steps[state.step_index];
                            *sync_rtx = true;
                            vp_announceFrequencies(state.channel.rx_frequency,
                                                   state.channel.tx_frequency,
                                                   queueFlags);
                        }
                    }
                    else if(msg.keys & KEY_DOWN || msg.keys & KNOB_LEFT)
                    {
                        // Decrement TX and RX frequency of 12.5KHz
                        if(_ui_freq_check_limits(state.channel.rx_frequency - freq_steps[state.step_index]) &&
                           _ui_freq_check_limits(state.channel.tx_frequency - freq_steps[state.step_index]))
                        {
                            state.channel.rx_frequency -= freq_steps[state.step_index];
                            state.channel.tx_frequency -= freq_steps[state.step_index];
                            *sync_rtx = true;
                            vp_announceFrequencies(state.channel.rx_frequency,
                                                   state.channel.tx_frequency,
                                                   queueFlags);
                        }
                    }
                    else if(msg.keys & KEY_F1)
                    {
                        if (state.settings.vpLevel > vpBeep)
                        {// quick press repeat vp, long press summary.
                            if (msg.long_press)
                                vp_announceChannelSummary(&state.channel, 0,
                                                          state.bank, vpAllInfo);
                            else
                                vp_replayLastPrompt();
                            f1Handled = true;
                        }
                        else
                        {
                            if (msg.long_press)
                            {
                                state.settings.dual_watch = !state.settings.dual_watch;
                                *sync_rtx = true;
                                vp_beep(BEEP_KEY_GENERIC, LONG_BEEP);
                            }
                            else
                            {
                                _ui_swapVfo(sync_rtx);
                            }
                            f1Handled = true;
                        }
                    }
                    else if(input_isNumberPressed(msg))
                    {
                        // Open Frequency input screen
                        state.ui_screen = MAIN_VFO_INPUT;
                        // Reset input position and selection
                        ui_state.input_position = 1;
                        ui_state.input_set = SET_RX;
                        // do not play  because we will also announce the number just entered.
                        vp_announceInputReceiveOrTransmit(false, vpqInit);
                        vp_queueInteger(input_getPressedNumber(msg));
                        vp_play();

                        ui_state.new_rx_frequency = 0;
                        ui_state.new_tx_frequency = 0;
                        // Save pressed number to calculare frequency and show in GUI
                        ui_state.input_number = input_getPressedNumber(msg);
                        // Calculate portion of the new frequency
                        ui_state.new_rx_frequency = _ui_freq_add_digit(ui_state.new_rx_frequency,
                                                                       ui_state.input_position,
                                                                       ui_state.input_number);
                    }
                }
            }
                break;
            // VFO frequency input screen
            case MAIN_VFO_INPUT:
                if(msg.keys & KEY_ENTER)
                {
                    _ui_fsm_confirmVFOInput(sync_rtx);
                }
                else if(msg.keys & KEY_ESC)
                {
                    // Cancel frequency input, return to VFO mode
                    state.ui_screen = MAIN_VFO;
                }
                else if(msg.keys & KEY_UP || msg.keys & KEY_DOWN)
                {
                    if(ui_state.input_set == SET_RX)
                    {
                        ui_state.input_set = SET_TX;
                        vp_announceInputReceiveOrTransmit(true, queueFlags);
                    }
                    else if(ui_state.input_set == SET_TX)
                    {
                        ui_state.input_set = SET_RX;
                        vp_announceInputReceiveOrTransmit(false, queueFlags);
                    }
                    // Reset input position
                    ui_state.input_position = 0;
                }
                else if(input_isNumberPressed(msg))
                {
                    _ui_fsm_insertVFONumber(msg, sync_rtx);
                }
                break;
            // MEM screen
            case MAIN_MEM:
                // Enable Tx in MAIN_MEM mode
                if (state.txDisable)
                {
                    state.txDisable = false;
                    *sync_rtx = true;
                }
                if (ui_state.input_locked)
                    break;
                // M17 Destination callsign input
                if(ui_state.edit_mode)
                {
                    {
                        if(msg.keys & KEY_ENTER)
                        {
                            _ui_textInputConfirm(ui_state.new_callsign);
                            // Save selected dst ID and disable input mode
                            strncpy(state.settings.m17_dest, ui_state.new_callsign, 10);
                            ui_state.edit_mode = false;
                            *sync_rtx = true;
                        }
                        else if(msg.keys & KEY_HASH)
                        {
                            // Save selected dst ID and disable input mode
                            strncpy(state.settings.m17_dest, "", 1);
                            ui_state.edit_mode = false;
                            *sync_rtx = true;
                        }
                        else if(msg.keys & KEY_ESC)
                            // Discard selected dst ID and disable input mode
                            ui_state.edit_mode = false;
                        else if(msg.keys & KEY_F1)
                        {
                            if (state.settings.vpLevel > vpBeep)
                            {
                                // Quick press repeat vp, long press summary.
                                if (msg.long_press)
                                {
                                    vp_announceChannelSummary(
                                            &state.channel,
                                            state.channel_index,
                                            state.bank,
                                            vpAllInfo);
                                }
                                else
                                {
                                    vp_replayLastPrompt();
                                }

                                f1Handled = true;
                            }
                        }
                        else if(msg.keys & KEY_UP || msg.keys & KEY_DOWN ||
                                msg.keys & KEY_LEFT || msg.keys & KEY_RIGHT)
                            _ui_textInputDel(ui_state.new_callsign);
                        else if(input_isCharPressed(msg))
                            _ui_textInputKeypad(ui_state.new_callsign, 9, msg, true);
                        break;
                    }
                }
                else
                {
                    if(msg.keys & KEY_ENTER)
                    {
                        // Save current main state
                        ui_state.last_main_state = state.ui_screen;
                        // Open Menu
                        state.ui_screen = MENU_TOP;
                    }
                    else if(msg.keys & KEY_ESC)
                    {
                        // Restore VFO channel
                        state.channel = state.vfo_channel;
                        // Update RTX configuration
                        *sync_rtx = true;
                        // Switch to VFO screen
                        state.ui_screen = MAIN_VFO;
                    }
                    else if(msg.keys & KEY_HASH)
                    {
                        if (state.channel.mode == OPMODE_DSTAR)
                        {
                            _ui_openReflectorMenu(true);
                        }
                        else if(state.channel.mode == OPMODE_M17)
                        {
                            if (msg.long_press)
                            {
                                ui_state.edit_mode = true;
                                _ui_textInputReset(ui_state.new_callsign,
                                        sizeof(ui_state.new_callsign));
                            }
                            else
                            {
                                _ui_openReflectorMenu(false);
                            }
                        }
                        else
                        {
                            if(!state.tone_enabled)
                            {
                                state.tone_enabled = true;
                                *sync_rtx = true;
                            }
                        }
                    }
                    else if(msg.keys & KEY_F1)
                    {
                        if (state.settings.vpLevel > vpBeep)
                        {// quick press repeat vp, long press summary.
                            if (msg.long_press)
                            {
                                vp_announceChannelSummary(&state.channel,
                                                          state.channel_index+1,
                                                          state.bank, vpAllInfo);
                            }
                            else
                            {
                                vp_replayLastPrompt();
                            }

                            f1Handled = true;
                        }
                    }
                    else if(msg.keys & KEY_UP || msg.keys & KNOB_RIGHT)
                    {
                        _ui_fsm_loadChannel(state.channel_index + 1, sync_rtx);
                        vp_announceChannelName(&state.channel,
                                               state.channel_index+1,
                                               queueFlags);
                    }
                    else if(msg.keys & KEY_DOWN || msg.keys & KNOB_LEFT)
                    {
                        _ui_fsm_loadChannel(state.channel_index - 1, sync_rtx);
                        vp_announceChannelName(&state.channel,
                                               state.channel_index+1,
                                               queueFlags);
                    }
                }
                break;
            // Top menu screen
            case MENU_TOP:
                if(msg.keys & KEY_UP || msg.keys & KNOB_LEFT)
                    _ui_menuUp(menu_num);
                else if(msg.keys & KEY_DOWN || msg.keys & KNOB_RIGHT)
                    _ui_menuDown(menu_num);
                else if(msg.keys & KEY_ENTER)
                {
                    switch(ui_state.menu_selected)
                    {
#ifndef CONFIG_NO_CODEPLUG
                        case M_BANK:
                            _ui_menuEnter(MENU_BANK);
                            break;
                        case M_CHANNEL:
                            _ui_menuEnter(MENU_CHANNEL);
                            break;
                        case M_CONTACTS:
                            _ui_menuEnter(MENU_CONTACTS);
                            break;
#endif
                        case M_APRS:
                            _ui_menuEnter(MENU_APRS);
                            break;
                        case M_SATELLITES:
                            _ui_menuEnter(MENU_SAT_LIST);
                            break;
#ifdef CONFIG_GPS
                        case M_GPS:
                            _ui_menuEnter(MENU_GPS);
                            break;
#endif
                        case M_SETTINGS:
                            _ui_menuEnter(MENU_SETTINGS);
                            break;
                        case M_INFO:
                            _ui_menuEnter(MENU_INFO);
                            break;
                    }
                }
                else if(msg.keys & KEY_ESC)
                    _ui_menuBack(ui_state.last_main_state);
                break;
            // Zone menu screen
            case MENU_BANK:
            // Channel menu screen
            case MENU_CHANNEL:
            // Contacts menu screen
            case MENU_CONTACTS:
                if(msg.keys & KEY_UP || msg.keys & KNOB_LEFT)
                    // Using 1 as parameter disables menu wrap around
                    _ui_menuUp(1);
                else if(msg.keys & KEY_DOWN || msg.keys & KNOB_RIGHT)
                {
                    if(state.ui_screen == MENU_BANK)
                    {
                        bankHdr_t bank;
                        // manu_selected is 0-based
                        // bank 0 means "All Channel" mode
                        // banks (1, n) are mapped to banks (0, n-1)
                        if(cps_readBankHeader(&bank, ui_state.menu_selected) != -1)
                            ui_state.menu_selected += 1;
                    }
                    else if(state.ui_screen == MENU_CHANNEL)
                    {
                        channel_t channel;
                        if(cps_readChannel(&channel, ui_state.menu_selected + 1) != -1)
                            ui_state.menu_selected += 1;
                    }
                    else if(state.ui_screen == MENU_CONTACTS)
                    {
                        contact_t contact;
                        if(cps_readContact(&contact, ui_state.menu_selected + 1) != -1)
                            ui_state.menu_selected += 1;
                    }
                }
                else if(msg.keys & KEY_ENTER)
                {
                    if(state.ui_screen == MENU_BANK)
                    {
                        bankHdr_t newbank;
                        int result = 0;
                        // If "All channels" is selected, load default bank
                        if(ui_state.menu_selected == 0)
                            state.bank_enabled = false;
                        else
                        {
                            state.bank_enabled = true;
                            result = cps_readBankHeader(&newbank, ui_state.menu_selected - 1);
                        }
                        if(result != -1)
                        {
                            state.bank = ui_state.menu_selected - 1;
                            // If we were in VFO mode, save VFO channel
                            if(ui_state.last_main_state == MAIN_VFO)
                                state.vfo_channel = state.channel;
                            // Load bank first channel
                            _ui_fsm_loadChannel(0, sync_rtx);
                            // Switch to MEM screen
                            state.ui_screen = MAIN_MEM;
                        }
                    }
                    if(state.ui_screen == MENU_CHANNEL)
                    {
                        // If we were in VFO mode, save VFO channel
                        if(ui_state.last_main_state == MAIN_VFO)
                            state.vfo_channel = state.channel;
                        _ui_fsm_loadChannel(ui_state.menu_selected, sync_rtx);
                        // Switch to MEM screen
                        state.ui_screen = MAIN_MEM;
                    }
                }
                else if(msg.keys & KEY_ESC)
                    _ui_menuBack(MENU_TOP);
                break;
#ifdef CONFIG_GPS
            // GPS menu screen
            case MENU_GPS:
                if ((msg.keys & KEY_F1) && (state.settings.vpLevel > vpBeep))
                {// quick press repeat vp, long press summary.
                    if (msg.long_press)
                        vp_announceGPSInfo(vpGPSAll);
                    else
                        vp_replayLastPrompt();
                    f1Handled = true;
                }
                else if(msg.keys & KEY_ESC)
                    _ui_menuBack(MENU_TOP);
                break;
#endif
            // APRS Last Heard list screen
            case MENU_APRS:
            {
                size_t cnt = aprs_rxLogCount();
                if (cnt > 0u) {
                    if (msg.keys & KEY_UP || msg.keys & KNOB_LEFT)
                        _ui_menuUp((uint8_t)cnt);
                    else if (msg.keys & KEY_DOWN || msg.keys & KNOB_RIGHT)
                        _ui_menuDown((uint8_t)cnt);
                    else if (msg.keys & KEY_ENTER) {
                        ui_state.aprs_selected = ui_state.menu_selected;
                        state.ui_screen = MENU_APRS_DETAIL;
                    } else if (msg.keys & KEY_STAR) {
                        aprs_rxLogClear();
                        ui_state.menu_selected = 0;
                        vp_beep(BEEP_KEY_GENERIC, SHORT_BEEP);
                    }
                }
                if (msg.keys & KEY_ESC)
                    _ui_menuBack(MENU_TOP);
                break;
            }
            // APRS packet detail screen
            case MENU_APRS_DETAIL:
                if (msg.keys & KEY_ESC) {
                    state.ui_screen = MENU_APRS;
                    ui_state.menu_selected = ui_state.aprs_selected;
                }
                break;
            // Satellite pass list screen
            case MENU_SAT_LIST:
            {
                size_t total = ui_sat_getListCount() + 1u; /* +1 for Sat Settings */
                if (msg.keys & KEY_UP || msg.keys & KNOB_LEFT)
                    _ui_menuUp((uint8_t)total);
                else if (msg.keys & KEY_DOWN || msg.keys & KNOB_RIGHT)
                    _ui_menuDown((uint8_t)total);
                else if (msg.keys & KEY_STAR) {
                    ui_sat_refreshList();
                    vp_beep(BEEP_KEY_GENERIC, SHORT_BEEP);
                } else if (msg.keys & KEY_ENTER) {
                    size_t cnt = ui_sat_getListCount();
                    if (ui_state.menu_selected >= cnt) {
                        ui_state.menu_selected = 0;
                        state.ui_screen = SETTINGS_SAT;
                    } else {
                        uint8_t satIdx = 0u;
                        const sat_pass_t *cachedPass = NULL;
                        if (ui_sat_getListPass(ui_state.menu_selected, &satIdx, &cachedPass)
                            && sat_tracker_startWithPass(satIdx, cachedPass, &state.time, &state.gps_data)) {
                            state.ui_screen = MENU_SAT_TRACK;
                            state.txDisable = false;
                            *sync_rtx = true;
                        }
                    }
                } else if (msg.keys & KEY_ESC) {
                    // Remember the place for the next time without GPS fix
                    if (sat_store_gpsNeedsSave())
                        sat_store_save();
                    _ui_menuBack(MENU_TOP);
                }
                break;
            }
            // Live Satellite Tracking screen (Doppler RX/TX + polar radar + RIT)
            case MENU_SAT_TRACK:
            {
                if (msg.keys & KNOB_RIGHT || msg.keys & KEY_RIGHT) {
                    sat_tracker_nudgeRit(500);
                } else if (msg.keys & KNOB_LEFT || msg.keys & KEY_LEFT) {
                    sat_tracker_nudgeRit(-500);
                } else if (msg.keys & KEY_STAR) {
                    // SO-50: arming tone for the next transmission
                    if (sat_tracker_toggleArm())
                        vp_beep(BEEP_KEY_GENERIC, SHORT_BEEP);
                } else if (msg.keys & KEY_0) {
                    sat_tracker_resetRit();
                    vp_beep(BEEP_KEY_GENERIC, SHORT_BEEP);
                } else if (msg.keys & KEY_HASH) {
                    _ui_stepPower(+1);
                    *sync_rtx = true;
                    vp_beep(BEEP_KEY_GENERIC, SHORT_BEEP);
                } else if (msg.keys & KEY_ENTER) {
                    sat_rf_target_t st;
                    sat_tracker_getRfTarget(&st);
                    if (st.active && st.isAprs && !st.isRxOnly) {
                        rtx_requestAprsBeacon();
                        vp_beep(BEEP_KEY_GENERIC, SHORT_BEEP);
                    }
                } else if (msg.keys & KEY_ESC) {
                    sat_tracker_stop();
                    state.ui_screen = MENU_SAT_LIST;
                    *sync_rtx = true;
                }
                break;
            }
            // Satellite settings (Auto GPS / Manual Grid / Min Elevation / Reset TLE)
            case SETTINGS_SAT:
            {
                static bool satCfgDirty = false;
                if (msg.keys & KEY_UP || msg.keys & KNOB_LEFT)
                    _ui_menuUp(4u);
                else if (msg.keys & KEY_DOWN || msg.keys & KNOB_RIGHT)
                    _ui_menuDown(4u);
                else if (msg.keys & KEY_ENTER || msg.keys & KEY_RIGHT) {
                    ui_sat_cycleSetting(ui_state.menu_selected);
                    // The catalog is erased with a second press
                    if (!ui_sat_isResetArmed())
                        satCfgDirty = true;
                    vp_beep(BEEP_KEY_GENERIC, SHORT_BEEP);
                } else if (msg.keys & KEY_STAR) {
                    sat_store_save();
                    satCfgDirty = false;
                    vp_beep(BEEP_KEY_GENERIC, LONG_BEEP);
                } else if (msg.keys & KEY_ESC) {
                    if (satCfgDirty) {
                        sat_store_save();
                        satCfgDirty = false;
                    }
                    ui_state.menu_selected = 0;
                    state.ui_screen = MENU_SAT_LIST;
                }
                break;
            }
            // Settings menu screen
            case MENU_SETTINGS:
                if(msg.keys & KEY_UP || msg.keys & KNOB_LEFT)
                    _ui_menuUp(settings_num);
                else if(msg.keys & KEY_DOWN || msg.keys & KNOB_RIGHT)
                    _ui_menuDown(settings_num);
                else if(msg.keys & KEY_ENTER)
                {
                    switch(ui_state.menu_selected)
                    {
                        case S_RADIO:
                            _ui_menuEnter(SETTINGS_RADIO);
                            break;
                        case S_TX:
                            _ui_menuEnter(SETTINGS_TX);
                            break;
                        case S_AUDIO:
                            _ui_menuEnter(SETTINGS_AUDIO);
                            break;
                        case S_DISPLAY:
                            _ui_menuEnter(SETTINGS_DISPLAY);
                            break;
                        case S_MODES:
                            _ui_menuEnter(SETTINGS_MODES);
                            break;
#if defined(CONFIG_GPS)
                        case S_GPS:
                            _ui_menuEnter(SETTINGS_GPS);
                            break;
#elif defined(CONFIG_RTC)
                        case S_TIMEDATE:
                            _ui_menuEnter(SETTINGS_TIMEDATE);
                            break;
#endif
                        case S_KEYS:
                            _ui_menuEnter(SETTINGS_ACCESSIBILITY);
                            break;
                        case S_SYSTEM:
                            _ui_menuEnter(SETTINGS_SYSTEM);
                            break;
                    }
                }
                else if(msg.keys & KEY_ESC)
                    _ui_menuBack(MENU_TOP);
                break;
            // Settings of each radio mode
            case SETTINGS_MODES:
                if(msg.keys & KEY_UP || msg.keys & KNOB_LEFT)
                    _ui_menuUp(settings_modes_num);
                else if(msg.keys & KEY_DOWN || msg.keys & KNOB_RIGHT)
                    _ui_menuDown(settings_modes_num);
                else if(msg.keys & KEY_ENTER)
                {
                    switch(ui_state.menu_selected)
                    {
                        case MO_FM:
                            _ui_menuEnter(SETTINGS_FM);
                            break;
#ifdef CONFIG_DSTAR
                        case MO_DSTAR:
                            _ui_menuEnter(SETTINGS_DSTAR);
                            break;
#endif
#ifdef CONFIG_M17
                        case MO_M17:
                            _ui_menuEnter(SETTINGS_M17);
                            break;
#endif
                        case MO_APRS:
                            _ui_menuEnter(SETTINGS_APRS);
                            break;
                    }
                }
                else if(msg.keys & KEY_ESC)
                    _ui_menuBack(MENU_SETTINGS);
                break;
            // Reset and credits
            case SETTINGS_SYSTEM:
                if(msg.keys & KEY_UP || msg.keys & KNOB_LEFT)
                    _ui_menuUp(settings_system_num);
                else if(msg.keys & KEY_DOWN || msg.keys & KNOB_RIGHT)
                    _ui_menuDown(settings_system_num);
                else if(msg.keys & KEY_ENTER)
                {
                    switch(ui_state.menu_selected)
                    {
                        case SY_RESET2DEFAULTS:
                            _ui_menuEnter(SETTINGS_RESET2DEFAULTS);
                            break;
                        case SY_ABOUT:
                            about_parent = SETTINGS_SYSTEM;
                            _ui_menuEnter(MENU_ABOUT);
                            break;
                    }
                }
                else if(msg.keys & KEY_ESC)
                    _ui_menuBack(MENU_SETTINGS);
                break;
            // Flash backup and restore menu screen
            case MENU_BACKUP_RESTORE:
                if(msg.keys & KEY_UP || msg.keys & KNOB_LEFT)
                    _ui_menuUp(settings_num);
                else if(msg.keys & KEY_DOWN || msg.keys & KNOB_RIGHT)
                    _ui_menuDown(settings_num);
                else if(msg.keys & KEY_ENTER)
                {

                    switch(ui_state.menu_selected)
                    {
                        case BR_BACKUP:
                            state.ui_screen = MENU_BACKUP;
                            break;
                        case BR_RESTORE:
                            state.ui_screen = MENU_RESTORE;
                            break;
                        default:
                            state.ui_screen = MENU_BACKUP_RESTORE;
                    }
                    // Reset menu selection
                    ui_state.menu_selected = 0;
                }
                else if(msg.keys & KEY_ESC)
                    _ui_menuBack(MENU_TOP);
                break;
            case MENU_BACKUP:
            case MENU_RESTORE:
                if(msg.keys & KEY_ESC)
                    _ui_menuBack(MENU_TOP);
                break;
            // Info menu screen
            case MENU_INFO:
                if(msg.keys & KEY_UP || msg.keys & KNOB_LEFT)
                    _ui_menuUp(info_num);
                else if(msg.keys & KEY_DOWN || msg.keys & KNOB_RIGHT)
                    _ui_menuDown(info_num);
                else if(msg.keys & KEY_ENTER)
                {
                    about_parent = MENU_INFO;
                    _ui_menuEnter(MENU_ABOUT);
                }
                else if(msg.keys & KEY_ESC)
                    _ui_menuBack(MENU_TOP);
                break;
            // About screen, scroll without rollover
            case MENU_ABOUT:
                if(msg.keys & KEY_UP || msg.keys & KNOB_LEFT)
                {
                    if(ui_state.menu_selected > 0)
                        ui_state.menu_selected -= 1;
                }
                else if(msg.keys & KEY_DOWN || msg.keys & KNOB_RIGHT)
                    ui_state.menu_selected += 1;
                else if(msg.keys & KEY_ESC)
                    _ui_menuBack(about_parent);
                break;
#ifdef CONFIG_RTC
            // Time&Date settings screen
            case SETTINGS_TIMEDATE:
                if(msg.keys & KEY_ENTER)
                {
                    // Switch to set Time&Date mode
                    state.ui_screen = SETTINGS_TIMEDATE_SET;
                    // Reset input position and selection
                    ui_state.input_position = 0;
                    memset(&ui_state.new_timedate, 0, sizeof(datetime_t));
                    vp_announceBuffer(&currentLanguage->timeAndDate,
                                      true, false, "dd/mm/yy");
                }
                else if(msg.keys & KEY_ESC)
#ifdef CONFIG_GPS
                    _ui_menuBack(SETTINGS_GPS);
#else
                    _ui_menuBack(MENU_SETTINGS);
#endif
                break;
            // Time&Date settings screen, edit mode
            case SETTINGS_TIMEDATE_SET:
                if(msg.keys & KEY_ENTER)
                {
                    // Save time only if all digits have been inserted
                    if(ui_state.input_position < TIMEDATE_DIGITS)
                        break;
                    // Return to Time&Date menu, saving values
                    // NOTE: The user inserted a local time, we must save an UTC time
                    datetime_t utc_time = localTimeToUtc(ui_state.new_timedate,
                                                         state.settings.utc_timezone);
                    platform_setTime(utc_time);
                    gps_clearClockDelta();
                    state.time = utc_time;
                    vp_announceSettingsTimeDate();
                    state.ui_screen = SETTINGS_TIMEDATE;
                }
                else if(msg.keys & KEY_ESC)
                    _ui_menuBack(SETTINGS_TIMEDATE);
                else if(input_isNumberPressed(msg))
                {
                    // Discard excess digits
                    if(ui_state.input_position > TIMEDATE_DIGITS)
                        break;
                    ui_state.input_position += 1;
                    ui_state.input_number = input_getPressedNumber(msg);
                    _ui_timedate_add_digit(&ui_state.new_timedate, ui_state.input_position,
                                            ui_state.input_number);
                }
                break;
#endif
            case SETTINGS_DISPLAY:
                if(msg.keys & KEY_LEFT || (ui_state.edit_mode &&
                   (msg.keys & KEY_DOWN || msg.keys & KNOB_LEFT)))
                {
                    switch(ui_state.menu_selected)
                    {
#ifdef CONFIG_SCREEN_BRIGHTNESS
                        case D_BRIGHTNESS:
                            _ui_changeBrightness(-5);
                            vp_announceSettingsInt(&currentLanguage->brightness, queueFlags,
                                                   state.settings.brightness);
                            break;
#endif
#ifdef CONFIG_SCREEN_CONTRAST
                        case D_CONTRAST:
                            _ui_changeContrast(-4);
                            vp_announceSettingsInt(&currentLanguage->brightness, queueFlags,
                                                   state.settings.contrast);
                            break;
#endif
                        case D_TIMER:
                            _ui_changeTimer(-1);
                            vp_announceDisplayTimer();
                            break;
                        case D_DIM:
                            if (state.settings.display_dim >= 5)
                                state.settings.display_dim -= 5;
                            else
                                state.settings.display_dim = 0;
                            break;
                        case D_BATTERY:
                            state.settings.showBatteryIcon = !state.settings.showBatteryIcon;
                            break;
                        default:
                            state.ui_screen = SETTINGS_DISPLAY;
                    }
                }
                else if(msg.keys & KEY_RIGHT || (ui_state.edit_mode &&
                        (msg.keys & KEY_UP || msg.keys & KNOB_RIGHT)))
                {
                    switch(ui_state.menu_selected)
                    {
#ifdef CONFIG_SCREEN_BRIGHTNESS
                        case D_BRIGHTNESS:
                            _ui_changeBrightness(+5);
                            vp_announceSettingsInt(&currentLanguage->brightness, queueFlags,
                                                   state.settings.brightness);
                            break;
#endif
#ifdef CONFIG_SCREEN_CONTRAST
                        case D_CONTRAST:
                            _ui_changeContrast(+4);
                            vp_announceSettingsInt(&currentLanguage->brightness, queueFlags,
                                                   state.settings.contrast);
                            break;
#endif
                        case D_TIMER:
                            _ui_changeTimer(+1);
                            vp_announceDisplayTimer();
                            break;
                        case D_DIM:
                            if (state.settings.display_dim <= 25)
                                state.settings.display_dim += 5;
                            else
                                state.settings.display_dim = 30;
                            break;
                        case D_BATTERY:
                            state.settings.showBatteryIcon = !state.settings.showBatteryIcon;
                            break;
                        default:
                            state.ui_screen = SETTINGS_DISPLAY;
                    }
                }
                else if(msg.keys & KEY_UP || msg.keys & KNOB_LEFT)
                    _ui_menuUp(display_num);
                else if(msg.keys & KEY_DOWN || msg.keys & KNOB_RIGHT)
                    _ui_menuDown(display_num);
                else if(msg.keys & KEY_ENTER)
                    ui_state.edit_mode = !ui_state.edit_mode;
                else if(msg.keys & KEY_ESC)
                    _ui_menuBack(MENU_SETTINGS);
                break;
#ifdef CONFIG_GPS
            case SETTINGS_GPS:
                if(msg.keys & KEY_LEFT || msg.keys & KEY_RIGHT ||
                   (ui_state.edit_mode &&
                   (msg.keys & KEY_DOWN || msg.keys & KNOB_LEFT ||
                    msg.keys & KEY_UP || msg.keys & KNOB_RIGHT)))
                {
                    switch(ui_state.menu_selected)
                    {
                        case G_ENABLED:
                            if(state.settings.gps_enabled)
                                state.settings.gps_enabled = 0;
                            else
                                state.settings.gps_enabled = 1;
                            vp_announceSettingsOnOffToggle(&currentLanguage->gpsEnabled,
                                                           queueFlags,
                                                           state.settings.gps_enabled);
                            break;
#ifdef CONFIG_RTC
                        case G_SET_TIME:
                            state.settings.gpsSetTime = !state.settings.gpsSetTime;
                            vp_announceSettingsOnOffToggle(&currentLanguage->gpsSetTime,
                                                           queueFlags,
                                                           state.settings.gpsSetTime);
                            break;
                        case G_TIMEZONE:
                            if(msg.keys & KEY_LEFT || msg.keys & KEY_DOWN ||
                               msg.keys & KNOB_LEFT)
                                state.settings.utc_timezone -= 1;
                            else if(msg.keys & KEY_RIGHT || msg.keys & KEY_UP ||
                                    msg.keys & KNOB_RIGHT)
                                state.settings.utc_timezone += 1;
                            vp_announceTimeZone(state.settings.utc_timezone, queueFlags);
                            break;
#endif
                        default:
                            break;
                    }
                }
                else if(msg.keys & KEY_UP || msg.keys & KNOB_LEFT)
                    _ui_menuUp(settings_gps_num);
                else if(msg.keys & KEY_DOWN || msg.keys & KNOB_RIGHT)
                    _ui_menuDown(settings_gps_num);
                else if(msg.keys & KEY_ENTER)
                {
#ifdef CONFIG_RTC
                    if(ui_state.menu_selected == G_TIMEDATE)
                        _ui_menuEnter(SETTINGS_TIMEDATE);
                    else
#endif
                        ui_state.edit_mode = !ui_state.edit_mode;
                }
                else if(msg.keys & KEY_ESC)
                    _ui_menuBack(MENU_SETTINGS);
                break;
#endif
            // Radio Settings
            case SETTINGS_RADIO:
            case SETTINGS_TX:
            case SETTINGS_AUDIO:
            {
                uint8_t page_size   = _ui_getRadioPageSize(state.ui_screen);
                bool editing_offset = _ui_getRadioItem(state.ui_screen,
                                                       ui_state.menu_selected) == R_OFFSET;
                // If the entry is selected with enter we are in edit_mode
                if (ui_state.edit_mode)
                {
                    switch(_ui_getRadioItem(state.ui_screen, ui_state.menu_selected))
                    {
                        case R_OFFSET:
                            // Handle offset frequency input
#if defined(CONFIG_UI_NO_KEYBOARD)
                            if(msg.long_press && msg.keys & KEY_ENTER)
                            {
                                // Long press on CONFIG_UI_NO_KEYBOARD causes digits to advance by one
                                ui_state.new_offset /= 10;
#else
                            if(msg.keys & KEY_ENTER)
                            {
#endif
                                // Apply new offset if it is within the hardware
                                // limits of the radio
                                freq_t new_freq = state.channel.rx_frequency + ui_state.new_offset;
                                if (_ui_freq_check_limits(new_freq))
                                {
                                    state.channel.tx_frequency = new_freq;
                                    vp_queueStringTableEntry(&currentLanguage->offset);
                                    vp_queueFrequency(ui_state.new_offset);
                                    ui_state.edit_mode = false;
                                }
                            }
                            else
                            if(msg.keys & KEY_ESC)
                            {
                                // Announce old frequency offset
                                vp_queueStringTableEntry(&currentLanguage->offset);
                                vp_queueFrequency((int32_t)state.channel.tx_frequency - (int32_t)state.channel.rx_frequency);
                            }
                            else if(msg.keys & KEY_UP || msg.keys & KEY_DOWN ||
                                    msg.keys & KEY_LEFT || msg.keys & KEY_RIGHT)
                            {
                                _ui_numberInputDel(&ui_state.new_offset);
                            }
#if defined(CONFIG_UI_NO_KEYBOARD)
                            else if(msg.keys & KNOB_LEFT || msg.keys & KNOB_RIGHT || msg.keys & KEY_ENTER)
#else
                            else if(input_isNumberPressed(msg))
#endif
                            {
                                _ui_numberInputKeypad(&ui_state.new_offset, msg);
                                ui_state.input_position += 1;
                            }
                            else if (msg.long_press && (msg.keys & KEY_F1) && (state.settings.vpLevel > vpBeep))
                            {
                                vp_queueFrequency(ui_state.new_offset);
                                f1Handled=true;
                            }
                            break;
                        case R_DIRECTION:
                            if(msg.keys & KEY_UP || msg.keys & KEY_DOWN ||
                               msg.keys & KEY_LEFT || msg.keys & KEY_RIGHT ||
                               msg.keys & KNOB_LEFT || msg.keys & KNOB_RIGHT)
                            {
                                // Invert frequency offset direction
                                if (state.channel.tx_frequency >= state.channel.rx_frequency)
                                    state.channel.tx_frequency -= 2 * ((int32_t)state.channel.tx_frequency - (int32_t)state.channel.rx_frequency);
                                else // Switch to positive offset
                                    state.channel.tx_frequency -= 2 * ((int32_t)state.channel.tx_frequency - (int32_t)state.channel.rx_frequency);
                            }
                            break;
                        case R_STEP:
                            if (msg.keys & KEY_UP || msg.keys & KEY_RIGHT || msg.keys & KNOB_RIGHT)
                            {
                                // Cycle over the available frequency steps
                                state.step_index++;
                                state.step_index %= n_freq_steps;
                            }
                            else if(msg.keys & KEY_DOWN || msg.keys & KEY_LEFT || msg.keys & KNOB_LEFT)
                            {
                                state.step_index += n_freq_steps;
                                state.step_index--;
                                state.step_index %= n_freq_steps;
                            }
                            break;
                        case R_POWER:
                            if (msg.keys & KEY_UP || msg.keys & KEY_RIGHT || msg.keys & KNOB_RIGHT)
                            {
                                _ui_stepPower(+1);
                                *sync_rtx = true;
                            }
                            else if (msg.keys & KEY_DOWN || msg.keys & KEY_LEFT || msg.keys & KNOB_LEFT)
                            {
                                _ui_stepPower(-1);
                                *sync_rtx = true;
                            }
                            break;
                        case R_DUALWATCH:
                            if (msg.keys & KEY_UP || msg.keys & KEY_DOWN ||
                                msg.keys & KEY_LEFT || msg.keys & KEY_RIGHT ||
                                msg.keys & KNOB_LEFT || msg.keys & KNOB_RIGHT)
                            {
                                state.settings.dual_watch = !state.settings.dual_watch;
                                *sync_rtx = true;
                            }
                            break;
                        case R_MICGAIN:
                            if (msg.keys & KEY_UP || msg.keys & KEY_RIGHT || msg.keys & KNOB_RIGHT)
                            {
                                if (state.settings.mic_gain <= 40)
                                    state.settings.mic_gain += 2;
                                else
                                    state.settings.mic_gain = 42;
                                *sync_rtx = true;
                            }
                            else if (msg.keys & KEY_DOWN || msg.keys & KEY_LEFT || msg.keys & KNOB_LEFT)
                            {
                                if (state.settings.mic_gain >= 2)
                                    state.settings.mic_gain -= 2;
                                else
                                    state.settings.mic_gain = 0;
                                *sync_rtx = true;
                            }
                            break;
                        case R_SPKGAIN:
                            if (msg.keys & KEY_UP || msg.keys & KEY_RIGHT || msg.keys & KNOB_RIGHT)
                            {
                                if (state.settings.spk_gain <= 95)
                                    state.settings.spk_gain += 5;
                                else
                                    state.settings.spk_gain = 100;
                                *sync_rtx = true;
                            }
                            else if (msg.keys & KEY_DOWN || msg.keys & KEY_LEFT || msg.keys & KNOB_LEFT)
                            {
                                if (state.settings.spk_gain >= 5)
                                    state.settings.spk_gain -= 5;
                                else
                                    state.settings.spk_gain = 0;
                                *sync_rtx = true;
                            }
                            break;
                        case R_VOLBAR:
                            if (msg.keys & KEY_UP || msg.keys & KEY_DOWN ||
                                msg.keys & KEY_LEFT || msg.keys & KEY_RIGHT ||
                                msg.keys & KNOB_LEFT || msg.keys & KNOB_RIGHT)
                            {
                                state.settings.spk_vol_bar = !state.settings.spk_vol_bar;
                            }
                            break;
                        case R_RXSAVE:
                            if (msg.keys & KEY_UP || msg.keys & KEY_RIGHT || msg.keys & KNOB_RIGHT)
                            {
                                state.settings.rx_save = (state.settings.rx_save + 1) % 3;
                                *sync_rtx = true;
                            }
                            else if (msg.keys & KEY_DOWN || msg.keys & KEY_LEFT || msg.keys & KNOB_LEFT)
                            {
                                state.settings.rx_save = (state.settings.rx_save + 2) % 3;
                                *sync_rtx = true;
                            }
                            break;
                        case R_TOT:
                            if (msg.keys & KEY_UP || msg.keys & KEY_RIGHT || msg.keys & KNOB_RIGHT)
                            {
                                state.settings.tot_idx = (uint8_t)((state.settings.tot_idx + 1u) % 6u);
                                *sync_rtx = true;
                            }
                            else if (msg.keys & KEY_DOWN || msg.keys & KEY_LEFT || msg.keys & KNOB_LEFT)
                            {
                                state.settings.tot_idx = (uint8_t)((state.settings.tot_idx + 5u) % 6u);
                                *sync_rtx = true;
                            }
                            break;
                        case R_BCL:
                            if (msg.keys & KEY_UP || msg.keys & KEY_DOWN ||
                                msg.keys & KEY_LEFT || msg.keys & KEY_RIGHT ||
                                msg.keys & KNOB_LEFT || msg.keys & KNOB_RIGHT)
                            {
                                state.settings.bcl_en = !state.settings.bcl_en;
                                *sync_rtx = true;
                            }
                            break;
                        case R_BEEP:
                            if (msg.keys & KEY_UP || msg.keys & KEY_DOWN ||
                                msg.keys & KEY_LEFT || msg.keys & KEY_RIGHT ||
                                msg.keys & KNOB_LEFT || msg.keys & KNOB_RIGHT)
                            {
                                state.settings.beep_en = !state.settings.beep_en;
                            }
                            break;
                        case R_ROGER:
                            if (msg.keys & KEY_UP || msg.keys & KEY_DOWN ||
                                msg.keys & KEY_LEFT || msg.keys & KEY_RIGHT ||
                                msg.keys & KNOB_LEFT || msg.keys & KNOB_RIGHT)
                            {
                                state.settings.roger_beep = !state.settings.roger_beep;
                                *sync_rtx = true;
                            }
                            break;
                        case R_AMRX:
                            if (msg.keys & KEY_UP || msg.keys & KEY_RIGHT || msg.keys & KNOB_RIGHT)
                            {
                                state.settings.am_rx_mode = (uint8_t)((state.settings.am_rx_mode + 1u) % 3u);
                                *sync_rtx = true;
                            }
                            else if (msg.keys & KEY_DOWN || msg.keys & KEY_LEFT || msg.keys & KNOB_LEFT)
                            {
                                state.settings.am_rx_mode = (uint8_t)((state.settings.am_rx_mode + 2u) % 3u);
                                *sync_rtx = true;
                            }
                            break;
                        default:
                            break;
                    }
                    // If ENTER or ESC are pressed, exit edit mode, R_OFFSET is managed separately
                    if((!editing_offset && msg.keys & KEY_ENTER) || msg.keys & KEY_ESC)
                    {
                        ui_state.edit_mode = false;
                        *sync_rtx = true;
                    }
                }
                else if(msg.keys & KEY_LEFT || msg.keys & KEY_RIGHT)
                {
                    int dir = (msg.keys & KEY_RIGHT) ? 1 : -1;
                    switch(_ui_getRadioItem(state.ui_screen, ui_state.menu_selected))
                    {
                        case R_POWER:
                            _ui_stepPower(dir);
                            *sync_rtx = true;
                            break;
                        case R_DUALWATCH:
                            state.settings.dual_watch = !state.settings.dual_watch;
                            *sync_rtx = true;
                            break;
                        case R_MICGAIN:
                        {
                            int g = (int)state.settings.mic_gain + (dir * 2);
                            if (g < 0) g = 0;
                            if (g > 42) g = 42;
                            state.settings.mic_gain = (uint8_t)g;
                            *sync_rtx = true;
                            break;
                        }
                        case R_SPKGAIN:
                        {
                            int g = (int)state.settings.spk_gain + (dir * 5);
                            if (g < 0) g = 0;
                            if (g > 100) g = 100;
                            state.settings.spk_gain = (uint8_t)g;
                            *sync_rtx = true;
                            break;
                        }
                        case R_VOLBAR:
                            state.settings.spk_vol_bar = !state.settings.spk_vol_bar;
                            break;
                        case R_RXSAVE:
                            state.settings.rx_save = (uint8_t)((state.settings.rx_save + (dir > 0 ? 1 : 2)) % 3);
                            *sync_rtx = true;
                            break;
                        case R_TOT:
                            state.settings.tot_idx = (uint8_t)((state.settings.tot_idx + (dir > 0 ? 1u : 5u)) % 6u);
                            *sync_rtx = true;
                            break;
                        case R_BCL:
                            state.settings.bcl_en = !state.settings.bcl_en;
                            *sync_rtx = true;
                            break;
                        case R_BEEP:
                            state.settings.beep_en = !state.settings.beep_en;
                            break;
                        case R_ROGER:
                            state.settings.roger_beep = !state.settings.roger_beep;
                            *sync_rtx = true;
                            break;
                        case R_AMRX:
                            state.settings.am_rx_mode = (uint8_t)((state.settings.am_rx_mode + (dir > 0 ? 1u : 2u)) % 3u);
                            *sync_rtx = true;
                            break;
                        default:
                            break;
                    }
                }
                else if(msg.keys & KEY_UP || msg.keys & KNOB_LEFT)
                    _ui_menuUp(page_size);
                else if(msg.keys & KEY_DOWN || msg.keys & KNOB_RIGHT)
                    _ui_menuDown(page_size);
                else if(msg.keys & KEY_ENTER) {
                    ui_state.edit_mode = true;
                    // If we are entering R_OFFSET clear temp offset
                    if (editing_offset)
                        ui_state.new_offset = 0;
                    // Reset input position
                    ui_state.input_position = 0;
                }
                else if(msg.keys & KEY_ESC)
                {
                    *sync_rtx = true;
                    _ui_menuBack(MENU_SETTINGS);
                }
                break;
            }
#ifdef CONFIG_M17
            // M17 Settings
            case SETTINGS_M17:
                if(ui_state.edit_mode)
                {
                    switch (ui_state.menu_selected)
                    {
                        case M17_CALLSIGN:
                            // Handle text input for M17 callsign
                            if(msg.keys & KEY_ENTER)
                            {
                                _ui_textInputConfirm(ui_state.new_callsign);
                                // Save selected callsign and disable input mode
                                strncpy(state.settings.callsign, ui_state.new_callsign, 10);
                                ui_state.edit_mode = false;
                                vp_announceBuffer(&currentLanguage->callsign,
                                                  false, true, state.settings.callsign);
                            }
                            else if(msg.keys & KEY_ESC)
                            {
                                // Discard selected callsign and disable input mode
                                ui_state.edit_mode = false;
                                vp_announceBuffer(&currentLanguage->callsign,
                                                  false, true, state.settings.callsign);
                            }
                            else if(msg.keys & KEY_UP || msg.keys & KEY_DOWN ||
                                     msg.keys & KEY_LEFT || msg.keys & KEY_RIGHT)
                            {
                                _ui_textInputDel(ui_state.new_callsign);
                            }
                            else if(input_isCharPressed(msg))
                            {
                                _ui_textInputKeypad(ui_state.new_callsign, 9, msg, true);
                            }
                            else if (msg.long_press && (msg.keys & KEY_F1) && (state.settings.vpLevel > vpBeep))
                            {
                                vp_announceBuffer(&currentLanguage->callsign,
                                                  true, true, ui_state.new_callsign);
                                f1Handled=true;
                            }
                            break;
                        case M17_METATEXT:
                            // Handle text input for M17 message text
                            if(msg.keys & KEY_ENTER)
                            {
                                _ui_textInputConfirm(ui_state.new_message);
                                // Save selected message and disable input mode
                                strncpy(state.settings.M17_meta_text, ui_state.new_message, 52);
                                ui_state.edit_message = false;
                                ui_state.edit_mode = false;
                                vp_announceBuffer(&currentLanguage->metaText,
                                                  false, true, state.settings.M17_meta_text);
                            }
                            else if(msg.keys & KEY_ESC)
                            {
                                // Discard selected message and disable input mode
                                ui_state.edit_message = false;
                                ui_state.edit_mode = false;
                                vp_announceBuffer(&currentLanguage->metaText,
                                                  false, true, state.settings.M17_meta_text);
                            }
                            else if(msg.keys & KEY_UP || msg.keys & KEY_DOWN ||
                                     msg.keys & KEY_LEFT || msg.keys & KEY_RIGHT)
                            {
                                _ui_textInputDel(ui_state.new_message);
                            }
                            else if(input_isCharPressed(msg))
                            {
                                _ui_textInputKeypad(ui_state.new_message, 52, msg, false);
                            }
                            else if (msg.long_press && (msg.keys & KEY_F1) && (state.settings.vpLevel > vpBeep))
                            {
                                vp_announceBuffer(&currentLanguage->metaText,
                                                  true, true, ui_state.new_message);
                                f1Handled=true;
                            }
                            break;
                        case M17_CAN:
                            if(msg.keys & KEY_DOWN || msg.keys & KNOB_LEFT)
                                _ui_changeM17Can(-1);
                            else if(msg.keys & KEY_UP || msg.keys & KNOB_RIGHT)
                                _ui_changeM17Can(+1);
                            else if(msg.keys & KEY_ENTER)
                                ui_state.edit_mode = !ui_state.edit_mode;
                            else if(msg.keys & KEY_ESC)
                                ui_state.edit_mode = false;
                            break;
                        case M17_CAN_RX:
                            if(msg.keys & KEY_LEFT || msg.keys & KEY_RIGHT ||
                                (ui_state.edit_mode &&
                                 (msg.keys & KEY_DOWN || msg.keys & KNOB_LEFT ||
                                  msg.keys & KEY_UP || msg.keys & KNOB_RIGHT)))
                            {
                                state.settings.m17_can_rx =
                                    !state.settings.m17_can_rx;
                            }
                            else if(msg.keys & KEY_ENTER)
                                ui_state.edit_mode = !ui_state.edit_mode;
                            else if(msg.keys & KEY_ESC)
                                ui_state.edit_mode = false;
                            break;
                        case M17_TX_POL:
                            if (msg.keys & KEY_LEFT || msg.keys & KEY_RIGHT ||
                                msg.keys & KEY_DOWN || msg.keys & KNOB_LEFT ||
                                msg.keys & KEY_UP || msg.keys & KNOB_RIGHT)
                            {
                                state.settings.m17_tx_pol = !state.settings.m17_tx_pol;
                                *sync_rtx = true;
                            }
                            else if (msg.keys & KEY_ENTER || msg.keys & KEY_ESC)
                                ui_state.edit_mode = false;
                            break;
                        case M17_RX_POL:
                            if (msg.keys & KEY_RIGHT || msg.keys & KEY_UP || msg.keys & KNOB_RIGHT)
                            {
                                state.settings.m17_polarity = (state.settings.m17_polarity + 1) % 3;
                                *sync_rtx = true;
                            }
                            else if (msg.keys & KEY_LEFT || msg.keys & KEY_DOWN || msg.keys & KNOB_LEFT)
                            {
                                state.settings.m17_polarity = (state.settings.m17_polarity + 2) % 3;
                                *sync_rtx = true;
                            }
                            else if (msg.keys & KEY_ENTER || msg.keys & KEY_ESC)
                                ui_state.edit_mode = false;
                            break;
                        case M17_TX_ENGINE:
                            if (msg.keys & KEY_LEFT || msg.keys & KEY_RIGHT ||
                                msg.keys & KEY_DOWN || msg.keys & KNOB_LEFT ||
                                msg.keys & KEY_UP || msg.keys & KNOB_RIGHT)
                            {
                                state.settings.m17_tx_engine = !state.settings.m17_tx_engine;
                                *sync_rtx = true;
                            }
                            else if (msg.keys & KEY_ENTER || msg.keys & KEY_ESC)
                                ui_state.edit_mode = false;
                            break;
                        case M17_RXALL:
                            if (msg.keys & KEY_LEFT || msg.keys & KEY_RIGHT ||
                                msg.keys & KEY_DOWN || msg.keys & KNOB_LEFT ||
                                msg.keys & KEY_UP || msg.keys & KNOB_RIGHT)
                            {
                                state.settings.m17_rx_all = !state.settings.m17_rx_all;
                                *sync_rtx = true;
                            }
                            else if (msg.keys & KEY_ENTER || msg.keys & KEY_ESC)
                                ui_state.edit_mode = false;
                            break;
                        case M17_DEVTRIM:
                            if (msg.keys & KEY_RIGHT || msg.keys & KEY_UP || msg.keys & KNOB_RIGHT)
                            {
                                if (state.settings.m17_dev_trim <= 36)
                                    state.settings.m17_dev_trim += 4;
                                else
                                    state.settings.m17_dev_trim = 40;
                                *sync_rtx = true;
                            }
                            else if (msg.keys & KEY_LEFT || msg.keys & KEY_DOWN || msg.keys & KNOB_LEFT)
                            {
                                if (state.settings.m17_dev_trim >= -36)
                                    state.settings.m17_dev_trim -= 4;
                                else
                                    state.settings.m17_dev_trim = -40;
                                *sync_rtx = true;
                            }
                            else if (msg.keys & KEY_ENTER || msg.keys & KEY_ESC)
                                ui_state.edit_mode = false;
                            break;
                    }
                }
                else
                {
                    if(msg.keys & KEY_ENTER)
                    {
                        if (ui_state.menu_selected == M17_REFLECTOR)
                        {
                            _ui_openReflectorMenu(false);
                            break;
                        }
                        if (ui_state.menu_selected == M17_TXTEST)
                        {
                            state.channel.mode = OPMODE_M17;
                            state.txDisable = false;
                            state.ui_screen = MAIN_VFO;
                            *sync_rtx = true;
                            rtx_requestM17TxTest();
                            vp_beep(BEEP_KEY_GENERIC, SHORT_BEEP);
                            break;
                        }

                        // Enable edit mode
                        ui_state.edit_mode = true;

                        // If callsign input, reset text input variables
                        if(ui_state.menu_selected == M17_CALLSIGN)
                        {
                            _ui_textInputReset(ui_state.new_callsign,
                                    sizeof(ui_state.new_callsign));
                            vp_announceBuffer(&currentLanguage->callsign,
                                            true, true, ui_state.new_callsign);
                        }
                        // If message input, reset text input variables
                        if(ui_state.menu_selected == M17_METATEXT)
                        {
                            //   ui_state.edit_mode = false;
                            ui_state.edit_message = true;
                            _ui_textInputReset(ui_state.new_message,
                                    sizeof(ui_state.new_message));
                            vp_announceBuffer(&currentLanguage->metaText,
                                            true, true, ui_state.new_message);
                        }
                    }
                    else if(msg.keys & KEY_UP || msg.keys & KNOB_LEFT)
                        _ui_menuUp(settings_m17_num);
                    else if(msg.keys & KEY_DOWN || msg.keys & KNOB_RIGHT)
                        _ui_menuDown(settings_m17_num);
                    else if((msg.keys & KEY_RIGHT) && (ui_state.menu_selected == M17_CAN))
                            _ui_changeM17Can(+1);
                    else if((msg.keys & KEY_LEFT)  && (ui_state.menu_selected == M17_CAN))
                            _ui_changeM17Can(-1);
                    else if((msg.keys & (KEY_LEFT | KEY_RIGHT)) && (ui_state.menu_selected == M17_TX_POL))
                    {
                        state.settings.m17_tx_pol = !state.settings.m17_tx_pol;
                        *sync_rtx = true;
                    }
                    else if((msg.keys & KEY_RIGHT) && (ui_state.menu_selected == M17_RX_POL))
                    {
                        state.settings.m17_polarity = (state.settings.m17_polarity + 1) % 3;
                        *sync_rtx = true;
                    }
                    else if((msg.keys & KEY_LEFT) && (ui_state.menu_selected == M17_RX_POL))
                    {
                        state.settings.m17_polarity = (state.settings.m17_polarity + 2) % 3;
                        *sync_rtx = true;
                    }
                    else if((msg.keys & (KEY_LEFT | KEY_RIGHT)) && (ui_state.menu_selected == M17_TX_ENGINE))
                    {
                        state.settings.m17_tx_engine = !state.settings.m17_tx_engine;
                        *sync_rtx = true;
                    }
                    else if((msg.keys & (KEY_LEFT | KEY_RIGHT)) && (ui_state.menu_selected == M17_RXALL))
                    {
                        state.settings.m17_rx_all = !state.settings.m17_rx_all;
                        *sync_rtx = true;
                    }
                    else if((msg.keys & KEY_RIGHT) && (ui_state.menu_selected == M17_DEVTRIM))
                    {
                        if (state.settings.m17_dev_trim <= 36)
                            state.settings.m17_dev_trim += 4;
                        else
                            state.settings.m17_dev_trim = 40;
                        *sync_rtx = true;
                    }
                    else if((msg.keys & KEY_LEFT) && (ui_state.menu_selected == M17_DEVTRIM))
                    {
                        if (state.settings.m17_dev_trim >= -36)
                            state.settings.m17_dev_trim -= 4;
                        else
                            state.settings.m17_dev_trim = -40;
                        *sync_rtx = true;
                    }
                    else if(msg.keys & KEY_ESC)
                    {
                        *sync_rtx = true;
                        _ui_menuBack(SETTINGS_MODES);
                    }
                }
                break;
#endif
#ifdef CONFIG_DSTAR
            case SETTINGS_DSTAR:
                if(ui_state.edit_mode)
                {
                    if(ui_state.menu_selected == DSTAR_TXMSG)
                    {
                        if(msg.keys & KEY_ENTER)
                        {
                            _ui_textInputConfirm(ui_state.new_message);
                            strncpy(state.settings.dstar_msg, ui_state.new_message, 20);
                            state.settings.dstar_msg[20] = '\0';
                            ui_state.edit_message = false;
                            ui_state.edit_mode = false;
                        }
                        else if(msg.keys & KEY_ESC)
                        {
                            ui_state.edit_message = false;
                            ui_state.edit_mode = false;
                        }
                        else if(msg.keys & KEY_UP || msg.keys & KEY_DOWN ||
                                msg.keys & KEY_LEFT || msg.keys & KEY_RIGHT)
                        {
                            _ui_textInputDel(ui_state.new_message);
                        }
                        else if(input_isCharPressed(msg))
                        {
                            _ui_textInputKeypad(ui_state.new_message, 20, msg, false);
                        }
                    }
                    else
                    {
                        uint8_t maxLen = (ui_state.menu_selected == DSTAR_SUFFIX) ? 4 : 8;
                        if(msg.keys & KEY_ENTER)
                        {
                            _ui_textInputConfirm(ui_state.new_callsign);
                            switch(ui_state.menu_selected)
                            {
                                case DSTAR_CALLSIGN:
                                    strncpy(state.settings.callsign, ui_state.new_callsign, 9);
                                    state.settings.callsign[9] = '\0';
                                    break;
                                case DSTAR_URCALL:
                                    strncpy(state.settings.dstar_urcall, ui_state.new_callsign, 8);
                                    state.settings.dstar_urcall[8] = '\0';
                                    break;
                                case DSTAR_RPT1:
                                    strncpy(state.settings.dstar_rpt1, ui_state.new_callsign, 8);
                                    state.settings.dstar_rpt1[8] = '\0';
                                    break;
                                case DSTAR_RPT2:
                                    strncpy(state.settings.dstar_rpt2, ui_state.new_callsign, 8);
                                    state.settings.dstar_rpt2[8] = '\0';
                                    break;
                                case DSTAR_SUFFIX:
                                    strncpy(state.settings.dstar_suffix, ui_state.new_callsign, 4);
                                    state.settings.dstar_suffix[4] = '\0';
                                    break;
                            }
                            ui_state.edit_mode = false;
                        }
                        else if(msg.keys & KEY_ESC)
                        {
                            ui_state.edit_mode = false;
                        }
                        else if(msg.keys & KEY_UP || msg.keys & KEY_DOWN ||
                                msg.keys & KEY_LEFT || msg.keys & KEY_RIGHT)
                        {
                            _ui_textInputDel(ui_state.new_callsign);
                        }
                        else if(input_isCharPressed(msg))
                        {
                            _ui_textInputKeypad(ui_state.new_callsign, maxLen, msg, true);
                        }
                    }
                }
                else
                {
                    if(msg.keys & KEY_ENTER)
                    {
                        if (ui_state.menu_selected == DSTAR_REFLECTOR)
                        {
                            _ui_openReflectorMenu(true);
                            break;
                        }
                        if (ui_state.menu_selected == DSTAR_AGC)
                        {
                            state.settings.dstar_agc = !state.settings.dstar_agc;
                            *sync_rtx = true;
                            break;
                        }
                        ui_state.edit_mode = true;
                        if(ui_state.menu_selected == DSTAR_TXMSG)
                        {
                            ui_state.edit_message = true;
                            _ui_textInputReset(ui_state.new_message,
                                               sizeof(ui_state.new_message));
                        }
                        else
                        {
                            ui_state.edit_message = false;
                            _ui_textInputReset(ui_state.new_callsign,
                                               sizeof(ui_state.new_callsign));
                        }
                    }
                    else if((msg.keys & (KEY_LEFT | KEY_RIGHT)) && (ui_state.menu_selected == DSTAR_AGC))
                    {
                        state.settings.dstar_agc = !state.settings.dstar_agc;
                        *sync_rtx = true;
                    }
                    else if(msg.keys & KEY_UP || msg.keys & KNOB_LEFT)
                        _ui_menuUp(settings_dstar_num);
                    else if(msg.keys & KEY_DOWN || msg.keys & KNOB_RIGHT)
                        _ui_menuDown(settings_dstar_num);
                    else if(msg.keys & KEY_ESC)
                    {
                        *sync_rtx = true;
                        _ui_menuBack(SETTINGS_MODES);
                    }
                }
                break;
#endif
            case SETTINGS_FM:
                if (ui_state.edit_mode)
                {
                    if (msg.keys & KEY_ESC)
                        ui_state.edit_mode = false;

                    switch (ui_state.menu_selected)
                    {
                        case CTCSS_Tone:
                            if (msg.keys & KEY_DOWN || msg.keys & KNOB_LEFT)
                            {
                                if (state.channel.fm.txTone == 0)
                                {
                                    state.channel.fm.txTone =
                                        CTCSS_FREQ_NUM - 1;
                                }
                                else
                                {
                                    state.channel.fm.txTone--;
                                }
                            }
                            else if (msg.keys & KEY_UP || msg.keys & KNOB_RIGHT)
                            {
                                state.channel.fm.txTone++;
                            } else if (msg.keys & KEY_ENTER) {
                                ui_state.edit_mode = false;
                            }
                            state.channel.fm.txTone %= CTCSS_FREQ_NUM;
                            state.channel.fm.rxTone = state.channel.fm.txTone;
                            *sync_rtx = true;
                            break;
                        case CTCSS_Enabled:
                            if (msg.keys & KEY_DOWN || msg.keys & KNOB_LEFT)
                            {
                                _ui_handleToneSelectScroll(true);
                            } else if (msg.keys & KEY_UP || msg.keys & KNOB_RIGHT)
                            {
                                _ui_handleToneSelectScroll(false);
                            } else if (msg.keys & KEY_ENTER) {
                                ui_state.edit_mode = false;
                            }

                            *sync_rtx = true;
                            break;
                    }
                }
                else if (msg.keys & KEY_UP || msg.keys & KNOB_LEFT)
                    _ui_menuUp(settings_fm_num);
                else if (msg.keys & KEY_DOWN || msg.keys & KNOB_RIGHT)
                    _ui_menuDown(settings_fm_num);
                else if (msg.keys & KEY_ENTER)
                    ui_state.edit_mode = !ui_state.edit_mode;
                else if (msg.keys & KEY_ESC)
                    _ui_menuBack(SETTINGS_MODES);
                break;

            case SETTINGS_APRS:
            {
                static const uint32_t aprsFreqTable[] = {
                    144930000u, /* AR / South America */
                    144800000u, /* EU / Region 1 */
                    144390000u, /* NA / Region 2 */
                    145175000u, /* AU */
                    144640000u, /* JP */
                    145825000u, /* ISS */
                };
                const size_t nAprsFreq = sizeof(aprsFreqTable) / sizeof(aprsFreqTable[0]);
                bool dec = (msg.keys & KEY_LEFT) ||
                           (ui_state.edit_mode && (msg.keys & KEY_DOWN || msg.keys & KNOB_LEFT));
                bool inc = (msg.keys & KEY_RIGHT) ||
                           (ui_state.edit_mode && (msg.keys & KEY_UP || msg.keys & KNOB_RIGHT));

                if (dec || inc)
                {
                    int dir = inc ? 1 : -1;
                    switch (ui_state.menu_selected)
                    {
                        case APRS_EN:
                            state.settings.aprs_en = !state.settings.aprs_en;
                            *sync_rtx = true;
                            break;
                        case APRS_FREQ:
                        {
                            size_t idx = 0;
                            for (size_t i = 0; i < nAprsFreq; i++)
                            {
                                if (state.settings.aprs_freq == aprsFreqTable[i])
                                {
                                    idx = i;
                                    break;
                                }
                            }
                            idx = (idx + nAprsFreq + (size_t)(dir > 0 ? 1 : -1)) % nAprsFreq;
                            state.settings.aprs_freq = aprsFreqTable[idx];
                            break;
                        }
                        case APRS_SSID:
                            state.settings.aprs_ssid = (uint8_t)((state.settings.aprs_ssid + 16 + dir) % 16);
                            break;
                        case APRS_INTERVAL:
                            state.settings.aprs_interval = (uint8_t)((state.settings.aprs_interval + 7 + dir) % 7);
                            break;
                        case APRS_SMART:
                            state.settings.aprs_smart = !state.settings.aprs_smart;
                            break;
                        case APRS_TXDELAY:
                        {
                            int d = (int)state.settings.aprs_tx_delay_ms + (dir * 25);
                            if (d < 0) d = 0;
                            if (d > (int)APRS_TX_DELAY_MAX_MS) d = (int)APRS_TX_DELAY_MAX_MS;
                            state.settings.aprs_tx_delay_ms = (uint16_t)d;
                            break;
                        }
                        default:
                            break;
                    }
                }
                else if (msg.keys & KEY_UP || msg.keys & KNOB_LEFT)
                    _ui_menuUp(settings_aprs_num);
                else if (msg.keys & KEY_DOWN || msg.keys & KNOB_RIGHT)
                    _ui_menuDown(settings_aprs_num);
                else if (msg.keys & KEY_ENTER)
                {
                    if (ui_state.menu_selected == APRS_BEACON)
                    {
                        rtx_requestAprsBeacon();
                        state.ui_screen = MAIN_VFO;
                        vp_beep(BEEP_KEY_GENERIC, SHORT_BEEP);
                    }
                    else
                    {
                        ui_state.edit_mode = !ui_state.edit_mode;
                    }
                }
                else if (msg.keys & KEY_ESC)
                {
                    *sync_rtx = true;
                    _ui_menuBack(SETTINGS_MODES);
                }
                break;
            }

            case MENU_REFLECTOR:
            {
                static const char *const m17Codes[] = {
                    "ARG", "USA", "EUR", "M17", "BRA", "WWD",
                    "ESP", "CAN", "GBR", "DEU", "ITA", "FRA"
                };
                const size_t nM17Codes = sizeof(m17Codes) / sizeof(m17Codes[0]);
                bool dec = (msg.keys & KEY_LEFT) ||
                           (ui_state.edit_mode && (msg.keys & KEY_DOWN || msg.keys & KNOB_LEFT));
                bool inc = (msg.keys & KEY_RIGHT) ||
                           (ui_state.edit_mode && (msg.keys & KEY_UP || msg.keys & KNOB_RIGHT));

                if (dec || inc)
                {
                    int dir = inc ? 1 : -1;
                    switch (ui_state.menu_selected)
                    {
                        case REFL_ITEM_ACTION:
                            ui_state.refl_action = (uint8_t)((ui_state.refl_action + REFL_ACT_COUNT + dir) % REFL_ACT_COUNT);
                            break;
                        case REFL_ITEM_PRESET:
                        {
                            size_t cnt = ui_state.refl_is_dstar
                                         ? refl_getDstarPresetCount()
                                         : refl_getM17PresetCount();
                            if (cnt > 0)
                            {
                                uint8_t next = (uint8_t)((ui_state.refl_preset + cnt + dir) % cnt);
                                _ui_loadReflectorPreset(next);
                            }
                            break;
                        }
                        case REFL_ITEM_PREFIX:
                            if (ui_state.refl_is_dstar)
                            {
                                ui_state.refl_prefix = (uint8_t)((ui_state.refl_prefix + DSTAR_PFX_COUNT + dir) % DSTAR_PFX_COUNT);
                            }
                            else
                            {
                                size_t idx = 0;
                                for (size_t i = 0; i < nM17Codes; i++)
                                {
                                    if (strcmp(ui_state.refl_code, m17Codes[i]) == 0)
                                    {
                                        idx = i;
                                        break;
                                    }
                                }
                                idx = (idx + nM17Codes + (size_t)(dir > 0 ? 1 : -1)) % nM17Codes;
                                strncpy(ui_state.refl_code, m17Codes[idx], 3);
                                ui_state.refl_code[3] = '\0';
                            }
                            break;
                        case REFL_ITEM_NUMBER:
                            if (ui_state.refl_is_dstar)
                                ui_state.refl_num = (uint16_t)((ui_state.refl_num + 1000 + dir) % 1000);
                            break;
                        case REFL_ITEM_MODULE:
                        {
                            int m = (int)(ui_state.refl_mod - 'A');
                            if (m < 0 || m >= 26) m = 0;
                            m = (m + 26 + dir) % 26;
                            ui_state.refl_mod = (char)('A' + m);
                            break;
                        }
                        default:
                            break;
                    }
                }
                else if (ui_state.refl_is_dstar &&
                         ui_state.menu_selected == REFL_ITEM_NUMBER &&
                         input_isNumberPressed(msg))
                {
                    uint8_t d = input_getPressedNumber(msg);
                    ui_state.refl_num = (uint16_t)(((ui_state.refl_num * 10u) + d) % 1000u);
                }
                else if (msg.keys & KEY_UP || msg.keys & KNOB_LEFT)
                    _ui_menuUp(menu_reflector_num);
                else if (msg.keys & KEY_DOWN || msg.keys & KNOB_RIGHT)
                    _ui_menuDown(menu_reflector_num);
                else if (msg.keys & KEY_ENTER)
                {
                    if (ui_state.menu_selected == REFL_ITEM_APPLY)
                        _ui_applyReflectorCommand(sync_rtx);
                    else
                        ui_state.edit_mode = !ui_state.edit_mode;
                }
                else if (msg.keys & KEY_ESC)
                {
                    if (ui_state.edit_mode)
                        ui_state.edit_mode = false;
                    else
                        _ui_menuBack(MAIN_VFO);
                }
                break;
            }

            case SETTINGS_ACCESSIBILITY:
                if(msg.keys & KEY_LEFT || (ui_state.edit_mode &&
                   (msg.keys & KEY_DOWN || msg.keys & KNOB_LEFT)))
                {
                    switch(ui_state.menu_selected)
                    {
                        case A_MACRO_LATCH:
                            _ui_changeMacroLatch(false);
                            break;
                        case A_LEVEL:
                            _ui_changeVoiceLevel(-1);
                            break;
                        case A_PHONETIC:
                            _ui_changePhoneticSpell(false);
                            break;
                        default:
                            state.ui_screen = SETTINGS_ACCESSIBILITY;
                    }
                }
                else if(msg.keys & KEY_RIGHT || (ui_state.edit_mode &&
                        (msg.keys & KEY_UP || msg.keys & KNOB_RIGHT)))
                {
                    switch(ui_state.menu_selected)
                    {
                        case A_MACRO_LATCH:
                            _ui_changeMacroLatch(true);
                            break;
                        case A_LEVEL:
                            _ui_changeVoiceLevel(1);
                            break;
                        case A_PHONETIC:
                            _ui_changePhoneticSpell(true);
                            break;
                        default:
                            state.ui_screen = SETTINGS_ACCESSIBILITY;
                    }
                }
                else if(msg.keys & KEY_UP || msg.keys & KNOB_LEFT)
                    _ui_menuUp(settings_accessibility_num);
                else if(msg.keys & KEY_DOWN || msg.keys & KNOB_RIGHT)
                    _ui_menuDown(settings_accessibility_num);
                else if(msg.keys & KEY_ENTER)
                    ui_state.edit_mode = !ui_state.edit_mode;
                else if(msg.keys & KEY_ESC)
                    _ui_menuBack(MENU_SETTINGS);
                break;
            case SETTINGS_RESET2DEFAULTS:
                if(! ui_state.edit_mode){
                    //require a confirmation ENTER, then another
                    //edit_mode is slightly misused to allow for this
                    if(msg.keys & KEY_ENTER)
                    {
                        ui_state.edit_mode = true;
                    }
                    else if(msg.keys & KEY_ESC)
                    {
                        _ui_menuBack(SETTINGS_SYSTEM);
                    }
                } else {
                    if(msg.keys & KEY_ENTER)
                    {
                        ui_state.edit_mode = false;
                        state_resetSettingsAndVfo();
                        _ui_menuBack(SETTINGS_SYSTEM);
                    }
                    else if(msg.keys & KEY_ESC)
                    {
                        ui_state.edit_mode = false;
                        _ui_menuBack(SETTINGS_SYSTEM);
                    }
                }
                break;
        }

        // Enable Tx if and only if in MAIN_VFO, MAIN_MEM or MENU_SAT_TRACK and macro menu is closed
        bool allowTx = ((state.ui_screen == MAIN_VFO)
                        || (state.ui_screen == MAIN_MEM)
                        || (state.ui_screen == MENU_SAT_TRACK))
                       && (macro_menu == false);
        if (state.txDisable == allowTx)
        {
            state.txDisable = !allowTx;
            *sync_rtx = true;
        }
        if (!f1Handled && (msg.keys & KEY_F1) && (state.settings.vpLevel > vpBeep))
        {
            vp_replayLastPrompt();
        }
        else if ((priorUIScreen!=state.ui_screen) && state.settings.vpLevel > vpLow)
        {
            // When we switch to VFO or Channel screen, we need to announce it.
            // Likewise for information screens.
            // All other cases are handled as needed.
            vp_announceScreen(state.ui_screen);
        }
        // generic beep for any keydown if beep is enabled.
        // At vp levels higher than beep, keys will generate voice so no need
        // to beep or you'll get an unwanted click.
        if ((msg.keys &0xffff) && (state.settings.vpLevel == vpBeep))
            vp_beep(BEEP_KEY_GENERIC, SHORT_BEEP);
        // If we exit and re-enter the same menu, we want to ensure it speaks.
        if (msg.keys & KEY_ESC)
            _ui_reset_menu_anouncement_tracking();
    }
    else if(event.type == EVENT_STATUS)
    {
#ifdef CONFIG_GPS
        if ((state.ui_screen == MENU_GPS) &&
            (!vp_isPlaying()) &&
            (state.settings.vpLevel > vpLow) &&
            (!txOngoing && !rtx_rxSquelchOpen()))
        {// automatically read speed and direction changes only!
            enum vpGPSInfoFlags whatChanged = GetGPSDirectionOrSpeedChanged();
            if (whatChanged != vpGPSNone)
                vp_announceGPSInfo(whatChanged);
        }
#endif //            CONFIG_GPS

        if (!txOngoing && state.dtmf_tone != 0)
        {
            state.dtmf_tone = 0;
            *sync_rtx = true;
        }

        if (txOngoing || rtx_rxSquelchOpen() || (state.volume != last_state.volume))
        {
            _ui_exitStandby(now);
            return;
        }

        // Who points an antenna does not press keys: keep the screen on, or turn
        // it on, from one minute before a satellite rises until it sets.
        if ((state.ui_screen == MENU_SAT_TRACK) && sat_tracker_isPassNear(60))
        {
            _ui_exitStandby(now);
            return;
        }

        if (_ui_checkStandby(now - last_event_tick))
        {
            _ui_enterStandby();
        }
    }
}

bool ui_updateGUI()
{
#if CONFIG_SCREEN_HEIGHT >= 300
    // Also on the other screens, and when there is nothing to redraw
    _ui_updateActivity();

#endif
    if(redraw_needed == false)
        return false;

    if(!layout_ready)
    {
        _ui_calculateLayout(&layout);
        layout_ready = true;
    }
    // Draw current GUI page
    switch(last_state.ui_screen)
    {
        // VFO main screen
        case MAIN_VFO:
            _ui_drawMainVFO(&ui_state);
            break;
        // VFO frequency input screen
        case MAIN_VFO_INPUT:
            _ui_drawMainVFOInput(&ui_state);
            break;
        // MEM main screen
        case MAIN_MEM:
            _ui_drawMainMEM(&ui_state);
            break;
        // Top menu screen
        case MENU_TOP:
            _ui_drawMenuTop(&ui_state);
            break;
        // Zone menu screen
        case MENU_BANK:
            _ui_drawMenuBank(&ui_state);
            break;
        // Channel menu screen
        case MENU_CHANNEL:
            _ui_drawMenuChannel(&ui_state);
            break;
        // Contacts menu screen
        case MENU_CONTACTS:
            _ui_drawMenuContacts(&ui_state);
            break;
#ifdef CONFIG_GPS
        // GPS menu screen
        case MENU_GPS:
            _ui_drawMenuGPS();
            break;
#endif
        // APRS Last Heard & detail screens
        case MENU_APRS:
            _ui_drawMenuAprs(&ui_state);
            break;
        case MENU_APRS_DETAIL:
            _ui_drawMenuAprsDetail(&ui_state);
            break;
        case MENU_SAT_LIST:
            _ui_drawMenuSatList(&ui_state);
            break;
        case MENU_SAT_TRACK:
            _ui_drawMenuSatTrack(&ui_state);
            break;
        case SETTINGS_SAT:
            _ui_drawSettingsSat(&ui_state);
            break;
        // Settings menu screen
        case MENU_SETTINGS:
            _ui_drawMenuSettings(&ui_state);
            break;
        // Flash backup and restore screen
        case MENU_BACKUP_RESTORE:
            _ui_drawMenuBackupRestore(&ui_state);
            break;
        // Flash backup screen
        case MENU_BACKUP:
            _ui_drawMenuBackup(&ui_state);
            break;
        // Flash restore screen
        case MENU_RESTORE:
            _ui_drawMenuRestore(&ui_state);
            break;
        // Info menu screen
        case MENU_INFO:
            _ui_drawMenuInfo(&ui_state);
            break;
        // About menu screen
        case MENU_ABOUT:
            _ui_drawMenuAbout(&ui_state);
            break;
#ifdef CONFIG_RTC
        // Time&Date settings screen
        case SETTINGS_TIMEDATE:
            _ui_drawSettingsTimeDate();
            break;
        // Time&Date settings screen, edit mode
        case SETTINGS_TIMEDATE_SET:
            _ui_drawSettingsTimeDateSet(&ui_state);
            break;
#endif
        // Display settings screen
        case SETTINGS_DISPLAY:
            _ui_drawSettingsDisplay(&ui_state);
            break;
#ifdef CONFIG_GPS
        // GPS settings screen
        case SETTINGS_GPS:
            _ui_drawSettingsGPS(&ui_state);
            break;
#endif
#ifdef CONFIG_M17
        // M17 settings screen
        case SETTINGS_M17:
            _ui_drawSettingsM17(&ui_state);
            break;
#endif
#ifdef CONFIG_DSTAR
        // D-Star settings screen
        case SETTINGS_DSTAR:
            _ui_drawSettingsDstar(&ui_state);
            break;
#endif
        // FM settings screen
        case SETTINGS_FM:
            _ui_drawSettingsFM(&ui_state);
            break;
        case SETTINGS_APRS:
            _ui_drawSettingsAprs(&ui_state);
            break;
        case MENU_REFLECTOR:
            _ui_drawMenuReflector(&ui_state);
            break;
        case SETTINGS_ACCESSIBILITY:
            _ui_drawSettingsAccessibility(&ui_state);
            break;
        // Screen to support resetting Settings and VFO to defaults
        case SETTINGS_RESET2DEFAULTS:
            _ui_drawSettingsReset2Defaults(&ui_state);
            break;
        // Screen to set frequency offset and step
        case SETTINGS_RADIO:
        case SETTINGS_TX:
        case SETTINGS_AUDIO:
            _ui_drawSettingsRadio(&ui_state);
            break;
        case SETTINGS_MODES:
            _ui_drawSettingsModes(&ui_state);
            break;
        case SETTINGS_SYSTEM:
            _ui_drawSettingsSystem(&ui_state);
            break;
        // Low battery screen
        case LOW_BAT:
            _ui_drawLowBatteryScreen();
            break;
    }

    // If MACRO menu is active draw it
    if(macro_menu)
    {
        _ui_drawDarkOverlay();
        _ui_drawMacroMenu(&ui_state);
    }

    redraw_needed = false;
    return true;
}

bool ui_pushEvent(const uint8_t type, const uint32_t data)
{
    pthread_mutex_lock(&evQueue_mtx);

    // Coalesce redundant EVENT_STATUS ticks so a busy UI never drops key presses
    if((type == EVENT_STATUS) && evQueue_statusPending)
    {
        pthread_mutex_unlock(&evQueue_mtx);
        return true;
    }

    uint8_t newHead = (evQueue_wrPos + 1) % MAX_NUM_EVENTS;

    // Queue is full
    if(newHead == evQueue_rdPos)
    {
        pthread_mutex_unlock(&evQueue_mtx);
        return false;
    }

    event_t event;
    event.type    = type;
    event.payload = data;

    evQueue[evQueue_wrPos] = event;
    evQueue_wrPos = newHead;
    if(type == EVENT_STATUS)
        evQueue_statusPending = true;

    pthread_mutex_unlock(&evQueue_mtx);
    return true;
}

void ui_terminate()
{
}
