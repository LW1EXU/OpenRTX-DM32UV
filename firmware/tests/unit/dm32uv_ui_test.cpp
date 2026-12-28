/*
 * SPDX-FileCopyrightText: Copyright 2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 *
 * Settings screens of the default UI, driven with key presses.
 */
#include <catch2/catch_test_macros.hpp>
#include <cstring>
#include <string>
#include "core/event.h"
#include "core/input.h"
#include "core/state.h"
#include "interfaces/keyboard.h"
#include "ui/ui_default.h"

extern "C" {
void ui_updateFSM(bool *sync_rtx);
bool ui_pushEvent(const uint8_t type, const uint32_t data);
void ui_saveState();
int _ui_getRadioValueName(char *buf, uint8_t max_len, uint8_t index);
int _ui_getM17ValueName(char *buf, uint8_t max_len, uint8_t index);
}

namespace
{
// Send a key press, return true if the radio has to be reconfigured
bool press(uint32_t key)
{
    kbd_msg_t msg;
    msg.value = 0;
    msg.keys = key;

    bool sync = false;
    REQUIRE(ui_pushEvent(EVENT_KBD, msg.value));
    ui_updateFSM(&sync);
    ui_saveState();
    return sync;
}

// Open the radio settings and start editing the offset, their first entry
void editOffset()
{
    memset(&state, 0, sizeof(state));
    state.settings = default_settings;
    state.charge = 100;
    state.channel.mode = OPMODE_FM;
    state.channel.rx_frequency = 435000000u;
    state.channel.tx_frequency = 435000000u;
    state.ui_screen = SETTINGS_RADIO;
    press(KEY_ENTER);
}

std::string offsetText()
{
    char buf[MAX_ENTRY_LEN] = "";
    REQUIRE(_ui_getRadioValueName(buf, sizeof(buf), R_OFFSET) == 0);
    std::string text(buf);
    return text.substr(0, text.find_first_not_of("0123456789."));
}
} // namespace

TEST_CASE("The offset shows the zeros after the decimal point",
          "[dm32uv][ui]")
{
    memset(&last_state, 0, sizeof(last_state));
    last_state.ui_screen = SETTINGS_RADIO;
    last_state.channel.rx_frequency = 435000000u;

    const struct {
        uint32_t hz;
        const char *text;
    } cases[] = {
        { 5050000u, "5.05" },  { 2025000u, "2.025" }, { 5000000u, "5.0" },
        { 7600000u, "7.6" },   { 600000u, "600.0" },  { 12500u, "12.5" },
        { 1005u, "1.005" },    { 500u, "500.0" },
    };
    for (const auto &c : cases) {
        last_state.channel.tx_frequency = 435000000u + c.hz;
        CHECK(offsetText() == c.text);
    }
}

TEST_CASE("The offset is corrected and applied from the keypad",
          "[dm32uv][ui]")
{
    editOffset();
    press(KEY_5);
    press(KEY_0);
    press(KEY_1);
    press(KEY_UP); // Deletes the 1
    for (int i = 0; i < 4; i++)
        press(KEY_0);

    // The new frequency has to reach the radio now, not when leaving the menu
    CHECK(press(KEY_ENTER));
    CHECK(state.channel.tx_frequency == 435500000u);
}

TEST_CASE("A long M17 text is shortened without garbage", "[dm32uv][ui]")
{
    memset(&last_state, 0, sizeof(last_state));
    strcpy(last_state.settings.M17_meta_text, "OpenRTX DM-32UV");

    char buf[MAX_ENTRY_LEN] = "";
    REQUIRE(_ui_getM17ValueName(buf, sizeof(buf), M17_METATEXT) == 0);
    CHECK(std::string(buf) == "OpenRTX*");
}
