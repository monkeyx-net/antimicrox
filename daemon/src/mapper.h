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
#include "virtualpad.h"

#include <string>

namespace amx {

/** @brief Maps the input of one controller, implemented for each type of configuration file. */
class Mapper
{
  public:
    virtual ~Mapper() = default;

    virtual void button(int index, bool pressed) = 0;
    virtual void axis(int index, int value) = 0;
    virtual void hat(int index, int direction) = 0;
    /** @brief Processes stick movements, called after all axes are up to date. */
    virtual void flush() = 0;
    /** @brief Announces the resting position of an axis. */
    virtual void setInitialAxis(int index, int value) = 0;

    virtual void poll() = 0;
    virtual Millis deadline() const = 0;

    /** @returns path of the configuration file */
    virtual const std::string &path() const = 0;
    virtual int currentSet() const = 0;
    /** @returns path of the profile that has to replace the current one or an empty string */
    virtual std::string takeProfileRequest() = 0;

    /** @returns virtual controller that is used for the output or nullptr */
    virtual const VirtualPad *pad() const { return nullptr; }
};

} // namespace amx
