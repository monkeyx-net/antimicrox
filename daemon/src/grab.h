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

#include <set>
#include <string>
#include <vector>

namespace amx {

/** @returns descriptors of this process whose file path starts with the prefix */
std::set<int> openDescriptors(const std::string &prefix);

/** File descriptors of the kernel's input devices start with this path */
const char EVENT_DEVICES[] = "/dev/input/event";

/** @returns true for motion sensors, they have own input devices which send data all the time */
bool isMotionSensor(int descriptor);

/**
 * @brief Sleeps until one of the descriptors has new data.
 * @param timeout Maximal time in milliseconds
 * @returns true if there is new data
 */
bool waitForInput(const std::vector<int> &descriptors, int timeout);

/**
 * @brief Reserves input devices, so that other programs do not receive their events.
 *
 * The kernel sends the events only to the descriptor that was used to reserve
 * the device. It has to be the one of SDL, but SDL does not provide it.
 * Create the object before SDL opens the controller, grab() uses everything
 * that was opened since then. Closing the controller ends the reservation.
 */
class InputGrabber
{
  public:
    InputGrabber();
    /** @returns true if the kernel wakes us up as soon as the controller has new input */
    bool hasNewDevice() const;

    /** @returns false if no device could be reserved, the reason is logged */
    bool grab(const std::string &controllerName) const;

  private:
    std::set<int> m_before;
};

} // namespace amx
