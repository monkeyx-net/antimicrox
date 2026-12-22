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

#include "traceoutput.h"

#include <cstdio>

namespace amx {

void TraceOutput::key(int code, bool pressed)
{
    std::printf("key %d %s\n", code, pressed ? "press" : "release");
    std::fflush(stdout);
}

void TraceOutput::mouseButton(int button, bool pressed)
{
    std::printf("mouse button %d %s\n", button, pressed ? "press" : "release");
    std::fflush(stdout);
}

void TraceOutput::wheel(int x, int y)
{
    std::printf("wheel %d %d\n", x, y);
    std::fflush(stdout);
}

void TraceOutput::moveRelative(int x, int y)
{
    std::printf("move %d %d\n", x, y);
    std::fflush(stdout);
}

void TraceOutput::moveAbsolute(const double *x, const double *y)
{
    std::printf("position");
    for (const double *axis : {x, y})
    {
        if (axis)
            std::printf(" %.3f", *axis);
        else
            std::printf(" -");
    }
    std::printf("\n");
    std::fflush(stdout);
}

void TraceOutput::execute(const std::string &path, const std::string &arguments)
{
    std::printf("execute %s %s\n", path.c_str(), arguments.c_str());
    std::fflush(stdout);
}

} // namespace amx
