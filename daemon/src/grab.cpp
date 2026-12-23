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

#include "grab.h"
#include "log.h"

#include <algorithm>
#include <cerrno>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <linux/input.h>
#include <poll.h>
#include <sys/ioctl.h>

namespace amx {

std::set<int> openDescriptors(const std::string &prefix)
{
    std::set<int> result;
    std::error_code error;
    for (std::filesystem::directory_iterator it("/proc/self/fd", error), end; !error && it != end; it.increment(error))
    {
        std::error_code linkError; // the descriptor of the iterator itself can vanish
        const std::string target = std::filesystem::read_symlink(it->path(), linkError).string();
        if (!linkError && target.compare(0, prefix.size(), prefix) == 0)
            result.insert(std::atoi(it->path().filename().c_str()));
    }
    return result;
}

bool isMotionSensor(int descriptor)
{
    unsigned long properties[INPUT_PROP_MAX / (8 * sizeof(unsigned long)) + 1] = {};
    if (::ioctl(descriptor, EVIOCGPROP(sizeof(properties)), properties) < 0)
        return false;
    return (properties[0] >> INPUT_PROP_ACCELEROMETER) & 1;
}

bool waitForInput(const std::vector<int> &descriptors, int timeout)
{
    std::vector<pollfd> requests;
    for (const int descriptor : descriptors)
        requests.push_back({descriptor, POLLIN, 0});
    return ::poll(requests.data(), requests.size(), timeout) > 0;
}

InputGrabber::InputGrabber()
    : m_before(openDescriptors(EVENT_DEVICES))
{
}

bool InputGrabber::hasNewDevice() const
{
    const std::set<int> descriptors = openDescriptors(EVENT_DEVICES);
    return std::any_of(descriptors.begin(), descriptors.end(),
                       [&](int descriptor) { return m_before.count(descriptor) == 0 && !isMotionSensor(descriptor); });
}

bool InputGrabber::grab(const std::string &controllerName) const
{
    bool grabbed = false;
    std::string reason = "its input device was not found";
    for (const int descriptor : openDescriptors(EVENT_DEVICES))
    {
        if (m_before.count(descriptor) != 0)
            continue;
        if (::ioctl(descriptor, EVIOCGRAB, 1) == 0)
            grabbed = true;
        else
            reason = errno == EBUSY ? "another program has already reserved it" : std::strerror(errno);
    }

    if (grabbed)
        logMessage(LogLevel::Info, "Other programs do not receive input from " + controllerName);
    else
        logMessage(LogLevel::Warning, "Could not hide " + controllerName + " from other programs: " + reason);
    return grabbed;
}

} // namespace amx
