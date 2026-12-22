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

#include "uinputoutput.h"
#include "keymap.h"
#include "log.h"
#include "process.h"

#include <cerrno>
#include <cmath>
#include <cstring>
#include <fcntl.h>
#include <initializer_list>
#include <linux/uinput.h>
#include <stdexcept>
#include <sys/ioctl.h>
#include <unistd.h>

namespace amx {

namespace {

const int ABSOLUTE_RANGE = 32767;

int openUInput()
{
    int error = ENOENT;
    for (const char *path : {"/dev/uinput", "/dev/input/uinput", "/dev/misc/uinput"})
    {
        const int device = ::open(path, O_WRONLY | O_NONBLOCK | O_CLOEXEC);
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

void enable(int device, unsigned long request, std::initializer_list<int> values)
{
    for (const int value : values)
    {
        if (::ioctl(device, request, value) < 0)
            throw std::runtime_error("Could not configure uinput device: " + std::string(std::strerror(errno)));
    }
}

void create(int device, const char *name)
{
    // The newer UI_DEV_SETUP is not available in the old kernels of some handhelds
    uinput_user_dev description = {};
    std::strncpy(description.name, name, UINPUT_MAX_NAME_SIZE - 1);
    description.id.bustype = BUS_USB;
    description.id.version = 1;
    for (const int axis : {ABS_X, ABS_Y})
    {
        description.absmin[axis] = -ABSOLUTE_RANGE;
        description.absmax[axis] = ABSOLUTE_RANGE;
    }
    if (::write(device, &description, sizeof(description)) != static_cast<ssize_t>(sizeof(description)) ||
        ::ioctl(device, UI_DEV_CREATE) < 0)
        throw std::runtime_error("Could not create \"" + std::string(name) + "\": " + std::strerror(errno));
}

struct Event
{
    int type;
    int code;
    int value;
};

/** @brief Sends all events as a single update. */
void send(int device, std::initializer_list<Event> events)
{
    input_event buffer[4] = {};
    std::size_t count = 0;
    for (const Event &event : events)
    {
        buffer[count].type = static_cast<unsigned short>(event.type);
        buffer[count].code = static_cast<unsigned short>(event.code);
        buffer[count].value = event.value;
        count++;
    }
    buffer[count].type = EV_SYN;
    buffer[count].code = SYN_REPORT;
    count++;

    const ssize_t size = static_cast<ssize_t>(count * sizeof(input_event));
    if (::write(device, buffer, static_cast<std::size_t>(size)) != size)
        logMessage(LogLevel::Error, "Could not send event: " + std::string(std::strerror(errno)));
}

int mouseButtonCode(int button)
{
    switch (button)
    {
    case 1:
        return BTN_LEFT;
    case 2:
        return BTN_MIDDLE;
    case 3:
        return BTN_RIGHT;
    case 8:
        return BTN_SIDE;
    case 9:
        return BTN_EXTRA;
    default:
        return 0;
    }
}

} // namespace

UInputOutput::UInputOutput()
{
    try
    {
        m_keyboard = openUInput();
        enable(m_keyboard, UI_SET_EVBIT, {EV_KEY, EV_SYN});
        for (const int code : supportedKeys())
            enable(m_keyboard, UI_SET_KEYBIT, {code});
        create(m_keyboard, "antimicrox Keyboard Emulation");

        m_mouse = openUInput();
        enable(m_mouse, UI_SET_EVBIT, {EV_KEY, EV_SYN, EV_REL});
        enable(m_mouse, UI_SET_RELBIT, {REL_X, REL_Y, REL_WHEEL, REL_HWHEEL});
        enable(m_mouse, UI_SET_KEYBIT, {BTN_LEFT, BTN_RIGHT, BTN_MIDDLE, BTN_SIDE, BTN_EXTRA});
        create(m_mouse, "antimicrox Mouse Emulation");

        m_absoluteMouse = openUInput();
        enable(m_absoluteMouse, UI_SET_EVBIT, {EV_KEY, EV_SYN, EV_ABS});
        enable(m_absoluteMouse, UI_SET_KEYBIT, {BTN_LEFT, BTN_RIGHT, BTN_MIDDLE, BTN_SIDE, BTN_EXTRA, BTN_TOUCH});
        enable(m_absoluteMouse, UI_SET_ABSBIT, {ABS_X, ABS_Y});
        create(m_absoluteMouse, "antimicrox Abs Mouse Emulation");
    } catch (...)
    {
        close();
        throw;
    }
}

UInputOutput::~UInputOutput() { close(); }

void UInputOutput::close()
{
    for (int *device : {&m_keyboard, &m_mouse, &m_absoluteMouse})
    {
        if (*device < 0)
            continue;
        ::ioctl(*device, UI_DEV_DESTROY); // fails if the device was not created yet, that is fine
        ::close(*device);
        *device = -1;
    }
}

void UInputOutput::key(int code, bool pressed) { send(m_keyboard, {{EV_KEY, code, pressed}}); }

void UInputOutput::mouseButton(int button, bool pressed)
{
    const int code = mouseButtonCode(button);
    if (code != 0)
        send(m_mouse, {{EV_KEY, code, pressed}});
}

void UInputOutput::wheel(int x, int y)
{
    if (x != 0)
        send(m_mouse, {{EV_REL, REL_HWHEEL, x}});
    if (y != 0)
        send(m_mouse, {{EV_REL, REL_WHEEL, y}});
}

void UInputOutput::moveRelative(int x, int y) { send(m_mouse, {{EV_REL, REL_X, x}, {EV_REL, REL_Y, y}}); }

void UInputOutput::moveAbsolute(const double *x, const double *y)
{
    const auto scale = [](double value) { return static_cast<int>(std::lround(value * ABSOLUTE_RANGE)); };
    if (x && y)
        send(m_absoluteMouse, {{EV_ABS, ABS_X, scale(*x)}, {EV_ABS, ABS_Y, scale(*y)}});
    else if (x)
        send(m_absoluteMouse, {{EV_ABS, ABS_X, scale(*x)}});
    else if (y)
        send(m_absoluteMouse, {{EV_ABS, ABS_Y, scale(*y)}});
}

void UInputOutput::execute(const std::string &path, const std::string &arguments) { runDetached(path, arguments); }

} // namespace amx
