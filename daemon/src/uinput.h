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

#include <initializer_list>

namespace amx {

/**
 * @brief Opens the device file of the uinput module.
 * @param flags O_WRONLY or O_RDWR
 * @throws std::runtime_error with a hint how to solve the problem
 */
int openUInput(int flags);

/**
 * @brief Calls the same ioctl for every value.
 * @throws std::runtime_error if it is not supported
 */
void enableUInput(int device, unsigned long request, std::initializer_list<int> values);

} // namespace amx
