/* antimicrox Gamepad to KB+M event mapper
 *
 * This program is free software: you can redistribute it and/or modify
 * it under the terms of the GNU General Public License as published by
 * the Free Software Foundation, either version 3 of the License, or
 * (at your option) any later version.

 * This program is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
 * GNU General Public License for more details.

 * You should have received a copy of the GNU General Public License
 * along with this program.  If not, see <http://www.gnu.org/licenses/>.
 */

#include "keymap.h"

#include <algorithm>
#include <cstring>
#include <linux/input-event-codes.h>

namespace amx {

namespace {

struct KeyEntry
{
    int profileCode;
    int evdevCode;
};

const int NATIVE_KEY_PREFIX = 0x60000000;
/** Same range as announced by the uinput backend of the Qt application. */
const int LAST_BASIC_KEY = KEY_MICMUTE;

// clang-format off
/**
 * Generated from QtUInputKeyMapper (src/qtuinputkeymapper.cpp).
 * Sorted by profile code, comments contain Qt::Key names.
 */
const KeyEntry KEY_TABLE[] = {
    {0x00000020, KEY_SPACE}, // Key_Space
    {0x00000027, KEY_APOSTROPHE}, // Key_Apostrophe
    {0x0000002c, KEY_COMMA}, // Key_Comma
    {0x0000002d, KEY_MINUS}, // Key_Minus
    {0x0000002e, KEY_DOT}, // Key_Period
    {0x0000002f, KEY_SLASH}, // Key_Slash
    {0x00000030, KEY_0}, // Key_0
    {0x00000031, KEY_1}, // Key_1
    {0x00000032, KEY_2}, // Key_2
    {0x00000033, KEY_3}, // Key_3
    {0x00000034, KEY_4}, // Key_4
    {0x00000035, KEY_5}, // Key_5
    {0x00000036, KEY_6}, // Key_6
    {0x00000037, KEY_7}, // Key_7
    {0x00000038, KEY_8}, // Key_8
    {0x00000039, KEY_9}, // Key_9
    {0x0000003b, KEY_SEMICOLON}, // Key_Semicolon
    {0x0000003d, KEY_EQUAL}, // Key_Equal
    {0x0000003f, KEY_QUESTION}, // Key_Question
    {0x00000041, KEY_A}, // Key_A
    {0x00000042, KEY_B}, // Key_B
    {0x00000043, KEY_C}, // Key_C
    {0x00000044, KEY_D}, // Key_D
    {0x00000045, KEY_E}, // Key_E
    {0x00000046, KEY_F}, // Key_F
    {0x00000047, KEY_G}, // Key_G
    {0x00000048, KEY_H}, // Key_H
    {0x00000049, KEY_I}, // Key_I
    {0x0000004a, KEY_J}, // Key_J
    {0x0000004b, KEY_K}, // Key_K
    {0x0000004c, KEY_L}, // Key_L
    {0x0000004d, KEY_M}, // Key_M
    {0x0000004e, KEY_N}, // Key_N
    {0x0000004f, KEY_O}, // Key_O
    {0x00000050, KEY_P}, // Key_P
    {0x00000051, KEY_Q}, // Key_Q
    {0x00000052, KEY_R}, // Key_R
    {0x00000053, KEY_S}, // Key_S
    {0x00000054, KEY_T}, // Key_T
    {0x00000055, KEY_U}, // Key_U
    {0x00000056, KEY_V}, // Key_V
    {0x00000057, KEY_W}, // Key_W
    {0x00000058, KEY_X}, // Key_X
    {0x00000059, KEY_Y}, // Key_Y
    {0x0000005a, KEY_Z}, // Key_Z
    {0x0000005b, KEY_LEFTBRACE}, // Key_BracketLeft
    {0x0000005c, KEY_BACKSLASH}, // Key_Backslash
    {0x0000005d, KEY_RIGHTBRACE}, // Key_BracketRight
    {0x00000060, KEY_GRAVE}, // Key_QuoteLeft
    {0x01000000, KEY_ESC}, // Key_Escape
    {0x01000001, KEY_TAB}, // Key_Tab
    {0x01000003, KEY_BACKSPACE}, // Key_Backspace
    {0x01000004, KEY_ENTER}, // Key_Return
    {0x01000006, KEY_INSERT}, // Key_Insert
    {0x01000007, KEY_DELETE}, // Key_Delete
    {0x01000008, KEY_PAUSE}, // Key_Pause
    {0x01000009, KEY_PRINT}, // Key_Print
    {0x0100000a, KEY_SYSRQ}, // Key_SysReq
    {0x01000010, KEY_HOME}, // Key_Home
    {0x01000011, KEY_END}, // Key_End
    {0x01000012, KEY_LEFT}, // Key_Left
    {0x01000013, KEY_UP}, // Key_Up
    {0x01000014, KEY_RIGHT}, // Key_Right
    {0x01000015, KEY_DOWN}, // Key_Down
    {0x01000016, KEY_PAGEUP}, // Key_PageUp
    {0x01000017, KEY_PAGEDOWN}, // Key_PageDown
    {0x01000020, KEY_LEFTSHIFT}, // Key_Shift
    {0x01000021, KEY_LEFTCTRL}, // Key_Control
    {0x01000022, KEY_LEFTMETA}, // Key_Meta
    {0x01000023, KEY_LEFTALT}, // Key_Alt
    {0x01000024, KEY_CAPSLOCK}, // Key_CapsLock
    {0x01000025, KEY_NUMLOCK}, // Key_NumLock
    {0x01000026, KEY_SCROLLLOCK}, // Key_ScrollLock
    {0x01000030, KEY_F1}, // Key_F1
    {0x01000031, KEY_F2}, // Key_F2
    {0x01000032, KEY_F3}, // Key_F3
    {0x01000033, KEY_F4}, // Key_F4
    {0x01000034, KEY_F5}, // Key_F5
    {0x01000035, KEY_F6}, // Key_F6
    {0x01000036, KEY_F7}, // Key_F7
    {0x01000037, KEY_F8}, // Key_F8
    {0x01000038, KEY_F9}, // Key_F9
    {0x01000039, KEY_F10}, // Key_F10
    {0x0100003a, KEY_F11}, // Key_F11
    {0x0100003b, KEY_F12}, // Key_F12
    {0x0100003c, KEY_F13}, // Key_F13
    {0x0100003d, KEY_F14}, // Key_F14
    {0x0100003e, KEY_F15}, // Key_F15
    {0x0100003f, KEY_F16}, // Key_F16
    {0x01000040, KEY_F17}, // Key_F17
    {0x01000041, KEY_F18}, // Key_F18
    {0x01000042, KEY_F19}, // Key_F19
    {0x01000043, KEY_F20}, // Key_F20
    {0x01000044, KEY_F21}, // Key_F21
    {0x01000045, KEY_F22}, // Key_F22
    {0x01000046, KEY_F23}, // Key_F23
    {0x01000047, KEY_F24}, // Key_F24
    {0x01000055, KEY_COMPOSE}, // Key_Menu
    {0x01000058, KEY_HELP}, // Key_Help
    {0x01000061, KEY_BACK}, // Key_Back
    {0x01000062, KEY_FORWARDMAIL}, // Key_Forward
    {0x01000063, KEY_STOP}, // Key_Stop
    {0x01000064, KEY_REFRESH}, // Key_Refresh
    {0x01000070, KEY_VOLUMEDOWN}, // Key_VolumeDown
    {0x01000071, KEY_MUTE}, // Key_VolumeMute
    {0x01000072, KEY_VOLUMEUP}, // Key_VolumeUp
    {0x01000073, KEY_BASSBOOST}, // Key_BassBoost
    {0x01000080, KEY_PLAYPAUSE}, // Key_MediaPlay
    {0x01000081, KEY_STOPCD}, // Key_MediaStop
    {0x01000082, KEY_PREVIOUSSONG}, // Key_MediaPrevious
    {0x01000083, KEY_NEXTSONG}, // Key_MediaNext
    {0x01000084, KEY_RECORD}, // Key_MediaRecord
    {0x01000090, KEY_HOMEPAGE}, // Key_HomePage
    {0x01000091, KEY_FAVORITES}, // Key_Favorites
    {0x010000a0, KEY_MAIL}, // Key_LaunchMail
    {0x010000a1, KEY_MEDIA}, // Key_LaunchMedia
    {0x010000a2, KEY_COMPUTER}, // Key_Launch0
    {0x010000a3, KEY_CALC}, // Key_Launch1
    {0x010000a4, KEY_PROG1}, // Key_Launch2
    {0x010000a5, KEY_PROG2}, // Key_Launch3
    {0x010000a6, KEY_PROG3}, // Key_Launch4
    {0x010000a7, KEY_PROG4}, // Key_Launch5
    {0x010000b2, KEY_BRIGHTNESSUP}, // Key_MonBrightnessUp
    {0x010000b3, KEY_BRIGHTNESSDOWN}, // Key_MonBrightnessDown
    {0x010000b7, KEY_POWER}, // Key_PowerOff
    {0x010000be, KEY_SHOP}, // Key_Shop
    {0x010000c3, KEY_FINANCE}, // Key_Finance
    {0x010000cb, KEY_CALC}, // Key_Calculator
    {0x010000ce, KEY_CLOSE}, // Key_Close
    {0x010000cf, KEY_COPY}, // Key_Copy
    {0x010000d0, KEY_CUT}, // Key_Cut
    {0x010000d3, KEY_DOCUMENTS}, // Key_Documents
    {0x010000e2, KEY_PASTE}, // Key_Paste
    {0x010000e5, KEY_REPLY}, // Key_Reply
    {0x010000ea, KEY_SAVE}, // Key_Save
    {0x010000eb, KEY_SEND}, // Key_Send
    {0x010000fe, KEY_BATTERY}, // Key_Battery
    {0x010000ff, KEY_BLUETOOTH}, // Key_Bluetooth
    {0x01000100, KEY_WLAN}, // Key_WLAN
    {0x0100010c, KEY_SUSPEND}, // Key_Suspend
    {0x01001122, KEY_MUHENKAN}, // Key_Muhenkan
    {0x01001123, KEY_HENKAN}, // Key_Henkan
    {0x01001124, KEY_RO}, // Key_Romaji
    {0x01001125, KEY_HIRAGANA}, // Key_Hiragana
    {0x01001126, KEY_KATAKANA}, // Key_Katakana
    {0x01001127, KEY_KATAKANAHIRAGANA}, // Key_Hiragana_Katakana
    {0x0100112a, KEY_ZENKAKUHANKAKU}, // Key_Zenkaku_Hankaku
    {0x0100117e, KEY_SWITCHVIDEOMODE}, // Key_Mode_switch
    {0x01020001, KEY_CANCEL}, // Key_Cancel
    {0x01020004, KEY_SLEEP}, // Key_Sleep
    {0x01100020, KEY_CAMERA}, // Key_Camera
    {0x1000002a, KEY_KPASTERISK}, // Key_Asterisk (right/keypad)
    {0x1000002b, KEY_KPPLUS}, // Key_Plus (right/keypad)
    {0x1000002d, KEY_KPMINUS}, // Key_Minus (right/keypad)
    {0x1000002e, KEY_KPDOT}, // Key_Period (right/keypad)
    {0x1000002f, KEY_KPSLASH}, // Key_Slash (right/keypad)
    {0x11000006, KEY_INSERT}, // Key_Insert (right/keypad)
    {0x1100000b, KEY_LEFTMETA}, // Key_Clear (right/keypad)
    {0x11000010, KEY_HOME}, // Key_Home (right/keypad)
    {0x11000011, KEY_END}, // Key_End (right/keypad)
    {0x11000012, KEY_LEFT}, // Key_Left (right/keypad)
    {0x11000013, KEY_UP}, // Key_Up (right/keypad)
    {0x11000014, KEY_RIGHT}, // Key_Right (right/keypad)
    {0x11000015, KEY_DOWN}, // Key_Down (right/keypad)
    {0x11000016, KEY_PAGEUP}, // Key_PageUp (right/keypad)
    {0x11000017, KEY_PAGEDOWN}, // Key_PageDown (right/keypad)
    {0x11000020, KEY_RIGHTSHIFT}, // Key_Shift (right/keypad)
    {0x11000021, KEY_RIGHTCTRL}, // Key_Control (right/keypad)
    {0x11000022, KEY_RIGHTMETA}, // Key_Meta (right/keypad)
    {0x11000023, KEY_RIGHTALT}, // Key_Alt (right/keypad)
    {0x2000ff8d, KEY_KPENTER}, // X11 keysym 0xff8d (keypad)
    {0x2000ff9f, KEY_KPDOT}, // X11 keysym 0xff9f (keypad)
    {0x2000ffb0, KEY_KP0}, // X11 keysym 0xffb0 (keypad)
    {0x2000ffb1, KEY_KP1}, // X11 keysym 0xffb1 (keypad)
    {0x2000ffb2, KEY_KP2}, // X11 keysym 0xffb2 (keypad)
    {0x2000ffb3, KEY_KP3}, // X11 keysym 0xffb3 (keypad)
    {0x2000ffb4, KEY_KP4}, // X11 keysym 0xffb4 (keypad)
    {0x2000ffb5, KEY_KP5}, // X11 keysym 0xffb5 (keypad)
    {0x2000ffb6, KEY_KP6}, // X11 keysym 0xffb6 (keypad)
    {0x2000ffb7, KEY_KP7}, // X11 keysym 0xffb7 (keypad)
    {0x2000ffb8, KEY_KP8}, // X11 keysym 0xffb8 (keypad)
    {0x2000ffb9, KEY_KP9}, // X11 keysym 0xffb9 (keypad)
};
// clang-format on

} // namespace

int profileKeyToEvdev(int code)
{
    const KeyEntry *end = std::end(KEY_TABLE);
    const KeyEntry *entry = std::lower_bound(std::begin(KEY_TABLE), end, code,
                                             [](const KeyEntry &lhs, int rhs) { return lhs.profileCode < rhs; });
    if (entry != end && entry->profileCode == code)
        return entry->evdevCode;

    if (code > NATIVE_KEY_PREFIX)
        code -= NATIVE_KEY_PREFIX;

    return (code > KEY_RESERVED && code <= LAST_BASIC_KEY) ? code : 0;
}

int charToEvdev(char character, bool &shift)
{
    static const char LETTERS[] = "abcdefghijklmnopqrstuvwxyz";
    static const int LETTER_KEYS[] = {KEY_A, KEY_B, KEY_C, KEY_D, KEY_E, KEY_F, KEY_G, KEY_H, KEY_I,
                                      KEY_J, KEY_K, KEY_L, KEY_M, KEY_N, KEY_O, KEY_P, KEY_Q, KEY_R,
                                      KEY_S, KEY_T, KEY_U, KEY_V, KEY_W, KEY_X, KEY_Y, KEY_Z};
    static const char PLAIN[] = "1234567890-=[]\\;',./` \n\t";
    static const char SHIFTED[] = "!@#$%^&*()_+{}|:\"<>?~";
    static const int SYMBOL_KEYS[] = {KEY_1,         KEY_2,          KEY_3,         KEY_4,         KEY_5,          KEY_6,
                                      KEY_7,         KEY_8,          KEY_9,         KEY_0,         KEY_MINUS,      KEY_EQUAL,
                                      KEY_LEFTBRACE, KEY_RIGHTBRACE, KEY_BACKSLASH, KEY_SEMICOLON, KEY_APOSTROPHE, KEY_COMMA,
                                      KEY_DOT,       KEY_SLASH,      KEY_GRAVE,     KEY_SPACE,     KEY_ENTER,      KEY_TAB};

    shift = false;
    if (character == '\0')
        return 0;

    if (character >= 'A' && character <= 'Z')
    {
        shift = true;
        return LETTER_KEYS[character - 'A'];
    }
    if (const char *pos = std::strchr(LETTERS, character))
        return LETTER_KEYS[pos - LETTERS];
    if (const char *pos = std::strchr(PLAIN, character))
        return SYMBOL_KEYS[pos - PLAIN];
    if (const char *pos = std::strchr(SHIFTED, character))
    {
        shift = true;
        return SYMBOL_KEYS[pos - SHIFTED];
    }
    return 0;
}

std::vector<int> supportedKeys()
{
    std::vector<int> keys;
    for (int key = KEY_ESC; key <= LAST_BASIC_KEY; key++)
        keys.push_back(key);
    for (const KeyEntry &entry : KEY_TABLE)
    {
        if (entry.evdevCode > LAST_BASIC_KEY)
            keys.push_back(entry.evdevCode);
    }
    return keys;
}

} // namespace amx
