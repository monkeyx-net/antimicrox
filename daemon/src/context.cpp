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

#include "context.h"
#include "keymap.h"
#include "log.h"

#include <linux/input-event-codes.h>

namespace amx {

namespace {

/** A single burst could overflow the event buffers of the applications. */
const Millis TIME_BETWEEN_CHARACTERS = 2;

} // namespace

Context::Context(Output &out)
    : output(out)
    , mouse(*this)
{
}

void Context::pressKey(int code)
{
    if (m_keys[code]++ == 0)
        output.key(code, true);
}

void Context::releaseKey(int code)
{
    const auto it = m_keys.find(code);
    if (it == m_keys.end() || --it->second > 0)
        return;
    m_keys.erase(it);
    output.key(code, false);
}

void Context::pressMouseButton(int button)
{
    if (m_mouseButtons[button]++ == 0)
        output.mouseButton(button, true);
}

void Context::releaseMouseButton(int button)
{
    const auto it = m_mouseButtons.find(button);
    if (it == m_mouseButtons.end() || --it->second > 0)
        return;
    m_mouseButtons.erase(it);
    output.mouseButton(button, false);
}

void Context::addStroke(Stroke stroke)
{
    if (m_strokes.empty())
        m_nextStroke = std::max(m_nextStroke, now);
    m_strokes.push_back(std::move(stroke));
}

void Context::typeKey(int code, std::vector<int> modifiers, int holdTime)
{
    addStroke({code, std::move(modifiers), holdTime});
}

void Context::typeText(const std::string &text)
{
    bool usable = false;
    for (const char character : text)
    {
        bool shift = false;
        const int key = charToEvdev(character, shift);
        if (key == 0)
            continue;
        usable = true;
        addStroke({key, shift ? std::vector<int>{KEY_LEFTSHIFT} : std::vector<int>(), 0});
    }
    if (!usable)
        logMessage(LogLevel::Warning, "Text entry contains no characters of the US keyboard layout");
}

void Context::pressStroke(const Stroke &stroke)
{
    for (const int modifier : stroke.modifiers)
        pressKey(modifier);
    pressKey(stroke.key);
}

void Context::releaseStroke(const Stroke &stroke)
{
    releaseKey(stroke.key);
    for (const int modifier : stroke.modifiers)
        releaseKey(modifier);
}

void Context::processStroke()
{
    const Stroke &stroke = m_strokes.front();
    if (!m_strokePressed)
    {
        pressStroke(stroke);
        if (stroke.holdTime > 0)
        {
            m_strokePressed = true;
            m_nextStroke = now + stroke.holdTime;
            return;
        }
    }
    releaseStroke(stroke);
    m_strokePressed = false;
    m_nextStroke = now + std::max<Millis>(stroke.holdTime, TIME_BETWEEN_CHARACTERS);
    m_strokes.pop_front();
}

void Context::poll()
{
    if (!m_strokes.empty() && now >= m_nextStroke)
        processStroke();
    mouse.poll();
}

Millis Context::deadline() const
{
    const Millis mouseDeadline = mouse.deadline();
    return m_strokes.empty() ? mouseDeadline : std::min(m_nextStroke, mouseDeadline);
}

} // namespace amx
