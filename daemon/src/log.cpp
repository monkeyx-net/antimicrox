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

#include "log.h"

#include <cstdio>

namespace amx {

namespace {
LogLevel currentLevel = LogLevel::Info;
}

void setLogLevel(LogLevel level) { currentLevel = level; }

void logMessage(LogLevel level, const std::string &message)
{
    static const char *const NAMES[] = {"", "error: ", "warning: ", "", "debug: "};
    if (level != LogLevel::None && level <= currentLevel)
        std::fprintf(stderr, "%s%s\n", NAMES[static_cast<int>(level)], message.c_str());
}

} // namespace amx
