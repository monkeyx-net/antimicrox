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

void Context::typeText(const std::string &text)
{
    if (m_text.empty())
        m_nextCharacter = now;
    for (const char character : text)
    {
        bool shift = false;
        if (charToEvdev(character, shift) != 0)
            m_text += character;
    }
    if (m_text.empty())
        logMessage(LogLevel::Warning, "Text entry contains no characters of the US keyboard layout");
}

void Context::typeNextCharacter()
{
    bool shift = false;
    const int key = charToEvdev(m_text.front(), shift);
    m_text.erase(0, 1);

    if (shift)
        pressKey(KEY_LEFTSHIFT);
    pressKey(key);
    releaseKey(key);
    if (shift)
        releaseKey(KEY_LEFTSHIFT);
}

void Context::poll()
{
    if (!m_text.empty() && now >= m_nextCharacter)
    {
        typeNextCharacter();
        m_nextCharacter = now + TIME_BETWEEN_CHARACTERS;
    }
    mouse.poll();
}

Millis Context::deadline() const
{
    const Millis mouseDeadline = mouse.deadline();
    return m_text.empty() ? mouseDeadline : std::min(m_nextCharacter, mouseDeadline);
}

} // namespace amx
