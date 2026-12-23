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

#include "virtualpad.h"

#include <algorithm>

namespace amx {

void RumbleMixer::upload(int id, const Effect &effect)
{
    // Games change running effects to adjust their strength
    ActiveEffect &active = m_effects[id];
    static_cast<Effect &>(active) = effect;
}

void RumbleMixer::play(int id, int count, Millis now)
{
    const auto it = m_effects.find(id);
    if (it == m_effects.end())
        return;
    ActiveEffect &effect = it->second;
    effect.start = count > 0 ? now + effect.delay : NEVER;
    effect.end = (count > 0 && effect.length > 0) ? effect.start + static_cast<Millis>(effect.length) * count : NEVER;
}

Rumble RumbleMixer::level(Millis now) const
{
    Rumble result;
    for (const auto &item : m_effects)
    {
        const ActiveEffect &effect = item.second;
        if (now < effect.start || now >= effect.end)
            continue;
        result.strong += effect.level.strong;
        result.weak += effect.level.weak;
    }
    const auto scale = [&](int value) {
        return static_cast<int>(static_cast<std::int64_t>(std::min(value, 65535)) * m_gain / 65535);
    };
    return {scale(result.strong), scale(result.weak)};
}

Millis RumbleMixer::deadline(Millis now) const
{
    Millis result = NEVER;
    for (const auto &item : m_effects)
    {
        for (const Millis time : {item.second.start, item.second.end})
        {
            if (time > now)
                result = std::min(result, time);
        }
    }
    return result;
}

} // namespace amx
