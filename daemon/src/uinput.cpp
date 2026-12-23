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

#include "uinput.h"

#include <cerrno>
#include <cstring>
#include <fcntl.h>
#include <stdexcept>
#include <string>
#include <sys/ioctl.h>

namespace amx {

int openUInput(int flags)
{
    int error = ENOENT;
    for (const char *path : {"/dev/uinput", "/dev/input/uinput", "/dev/misc/uinput"})
    {
        const int device = ::open(path, flags | O_NONBLOCK | O_CLOEXEC);
        if (device >= 0)
            return device;
        if (errno != ENOENT)
            error = errno;
    }

    std::string message = "Could not open /dev/uinput: " + std::string(std::strerror(error));
    if (error == ENOENT)
        message += ". Load the kernel module with \"modprobe uinput\"";
    else if (error == EACCES || error == EPERM)
        message += ". Install the udev rule 60-antimicrox-uinput.rules or run as root";
    throw std::runtime_error(message);
}

void enableUInput(int device, unsigned long request, std::initializer_list<int> values)
{
    for (const int value : values)
    {
        if (::ioctl(device, request, value) < 0)
            throw std::runtime_error("Could not configure uinput device: " + std::string(std::strerror(errno)));
    }
}

} // namespace amx
