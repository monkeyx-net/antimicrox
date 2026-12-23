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

#include <memory>
#include <string>

namespace amx {

class VirtualPad;

/** @brief Destination of all generated events. */
class Output
{
  public:
    virtual ~Output() = default;

    /** @param code evdev KEY_* code */
    virtual void key(int code, bool pressed) = 0;
    /** @param button Number as used in profiles: 1 left, 2 middle, 3 right, 8 side, 9 extra */
    virtual void mouseButton(int button, bool pressed) = 0;
    /** @param x Positive values scroll right. @param y Positive values scroll up. */
    virtual void wheel(int x, int y) = 0;
    virtual void moveRelative(int x, int y) = 0;
    /**
     * @brief Moves the pointer to an absolute position.
     * @param x,y Position from -1.0 (left/top) to 1.0 (right/bottom), axes
     *   with a null pointer keep their current position
     */
    virtual void moveAbsolute(const double *x, const double *y) = 0;
    virtual void execute(const std::string &path, const std::string &arguments) = 0;
    /** @throws std::runtime_error if the controller could not be created */
    virtual std::unique_ptr<VirtualPad> createPad() = 0;
};

} // namespace amx
