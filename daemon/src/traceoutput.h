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

#include "output.h"

namespace amx {

/** @brief Prints all events to stdout instead of sending them, used by --dry-run. */
class TraceOutput : public Output
{
  public:
    void key(int code, bool pressed) override;
    void mouseButton(int button, bool pressed) override;
    void wheel(int x, int y) override;
    void moveRelative(int x, int y) override;
    void moveAbsolute(const double *x, const double *y) override;
    void execute(const std::string &path, const std::string &arguments) override;
    std::unique_ptr<VirtualPad> createPad() override;
};

} // namespace amx
