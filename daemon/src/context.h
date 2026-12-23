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
#include <deque>
#include <limits>
#include <map>
#include <string>
#include <vector>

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
    /** @returns true if there are still keys that have to be typed */
    bool isTyping() const { return !m_strokes.empty(); }

    /**
     * @brief Presses a key in the background after all previous texts and keys.
     * @param holdTime Time until the release and until the next key
     */
    void typeKey(int code, std::vector<int> modifiers, int holdTime);

    void poll();
    /** @returns time when poll() has to be called again */
    Millis deadline() const;

  private:
    struct Stroke
    {
        int key;
        std::vector<int> modifiers;
        int holdTime;
    };

    void addStroke(Stroke stroke);
    void processStroke();
    void pressStroke(const Stroke &stroke);
    void releaseStroke(const Stroke &stroke);

    std::map<int, int> m_keys;
    std::map<int, int> m_mouseButtons;
    std::deque<Stroke> m_strokes;
    bool m_strokePressed = false;
    Millis m_nextStroke = 0;
};

} // namespace amx
