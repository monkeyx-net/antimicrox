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

#pragma once

#include <vector>

namespace amx {

/**
 * @brief Translates a key code stored in a profile into a Linux evdev code.
 *
 * Profiles store Qt::Key values (plus the "AntKey" extensions of the Qt
 * application) or, with nativeKeyPrefix, raw evdev codes.
 * @returns evdev KEY_* code or 0 if the key cannot be produced with uinput.
 */
int profileKeyToEvdev(int code);

/**
 * @brief Finds the key needed to type an ASCII character on a US layout.
 * @param[out] shift Set to true if shift has to be held.
 * @returns evdev KEY_* code or 0 if the character is not available.
 */
int charToEvdev(char character, bool &shift);

/** @brief All key codes that a virtual keyboard has to announce. */
std::vector<int> supportedKeys();

} // namespace amx
