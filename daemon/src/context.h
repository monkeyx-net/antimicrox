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

#include "mouse.h"
#include "output.h"

#include <algorithm>
#include <cstdint>
#include <limits>
#include <map>
#include <string>

namespace amx {

/** Time in milliseconds since an arbitrary point. */
using Millis = std::int64_t;

const Millis NEVER = std::numeric_limits<Millis>::max();

/**
 * @brief State shared by all devices.
 *
 * Keys can be held by several buttons (even of different controllers) at the
 * same time, they are released together with the last button.
 *
 * The time is only changed from outside, which makes all time dependent
 * behaviour reproducible in tests.
 */
class Context
{
  public:
    explicit Context(Output &output);

    Output &output;
    Millis now = 0;
    Mouse mouse;

    void pressKey(int code);
    void releaseKey(int code);
    void pressMouseButton(int button);
    void releaseMouseButton(int button);

    /** @brief Types the text in the background. */
    void typeText(const std::string &text);

    void poll();
    /** @returns time when poll() has to be called again */
    Millis deadline() const;

  private:
    void typeNextCharacter();

    std::map<int, int> m_keys;
    std::map<int, int> m_mouseButtons;
    std::string m_text;
    Millis m_nextCharacter = 0;
};

} // namespace amx
