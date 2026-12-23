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

#include <string>
#include <vector>

namespace amx {

/** @brief Splits arguments at spaces, except of those inside of quotes. No other shell syntax is supported. */
std::vector<std::string> splitArguments(const std::string &arguments);

/** @brief Starts a program or script which continues to run independently. */
void runDetached(const std::string &path, const std::string &arguments);

/**
 * @brief Closes all programs with this name.
 *
 * Asks them to exit first and kills those that are still running after the timeout.
 * @param name Exact name of the process or its executable file
 * @param timeout Time in milliseconds
 * @returns false if there was no such program or if it could not be closed
 */
bool closeProgram(const std::string &name, int timeout);

} // namespace amx
