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

#include "context.h"

#include <array>
#include <map>
#include <string>

namespace amx {

enum PadButton
{
    PadButtonA,
    PadButtonB,
    PadButtonX,
    PadButtonY,
    PadButtonL1,
    PadButtonR1,
    PadButtonL3,
    PadButtonR3,
    PadButtonBack,
    PadButtonStart,
    PadButtonGuide,
    PadButtonCount
};

enum PadAxis
{
    PadLeftX,
    PadLeftY,
    PadRightX,
    PadRightY,
    /** From 0 to PAD_TRIGGER_MAX */
    PadLeftTrigger,
    PadRightTrigger,
    /** D-pad: -1, 0 or 1 */
    PadHatX,
    PadHatY,
    PadAxisCount
};

const int PAD_TRIGGER_MAX = 255;

const int PAD_VENDOR = 0x045e;
const int PAD_PRODUCT = 0x028e;
/** Known by all versions of SDL, but current real controllers have a different one */
const int PAD_VERSION = 0x0104;

struct PadState
{
    std::array<bool, PadButtonCount> buttons = {};
    std::array<int, PadAxisCount> axes = {};
};

/** @brief Strength of both motors, from 0 to 65535. */
struct Rumble
{
    int strong = 0;
    int weak = 0;

    bool operator==(const Rumble &other) const { return strong == other.strong && weak == other.weak; }
};

/** @brief Calculates the vibration from the effects started by the games. */
class RumbleMixer
{
  public:
    struct Effect
    {
        Rumble level;
        /** Duration in milliseconds, zero for effects that have to be stopped */
        int length = 0;
        int delay = 0;
    };

    void upload(int id, const Effect &effect);
    void erase(int id) { m_effects.erase(id); }
    /** @param count Number of repetitions, zero stops the effect */
    void play(int id, int count, Millis now);
    /** @param gain Volume of all effects, from 0 to 65535 */
    void setGain(int gain) { m_gain = gain; }

    Rumble level(Millis now) const;
    /** @returns time of the next change that is not caused by the game */
    Millis deadline(Millis now) const;

  private:
    struct ActiveEffect : Effect
    {
        Millis start = NEVER;
        Millis end = NEVER;
    };

    std::map<int, ActiveEffect> m_effects;
    int m_gain = 65535;
};

/** @brief Virtual Xbox 360 controller. */
class VirtualPad
{
  public:
    virtual ~VirtualPad() = default;

    /** @brief Sends all changes as a single update. */
    virtual void send(const PadState &state) = 0;
    /** @brief Processes requests of the games. */
    virtual void poll(Millis now) = 0;
    virtual Rumble rumble(Millis now) const = 0;
    virtual Millis deadline(Millis now) const = 0;
    /** @returns file descriptor that is readable if poll() has to be called, or -1 */
    virtual int descriptor() const = 0;
    /** @returns path of the input device or an empty string if it is unknown */
    virtual const std::string &devicePath() const = 0;
};

} // namespace amx
