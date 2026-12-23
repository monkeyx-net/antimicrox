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

#include "uinputpad.h"
#include "log.h"
#include "uinput.h"

#include <cerrno>
#include <cstdlib>
#include <cstring>
#include <fcntl.h>
#include <filesystem>
#include <linux/uinput.h>
#include <stdexcept>
#include <sys/ioctl.h>
#include <unistd.h>
#include <vector>

namespace amx {

namespace {

/** In the order of PadButton */
const int BUTTONS[] = {BTN_A, BTN_B, BTN_X, BTN_Y, BTN_TL, BTN_TR, BTN_THUMBL, BTN_THUMBR, BTN_SELECT, BTN_START, BTN_MODE};
/** In the order of PadAxis */
const int AXES[] = {ABS_X, ABS_Y, ABS_RX, ABS_RY, ABS_Z, ABS_RZ, ABS_HAT0X, ABS_HAT0Y};
const int MAX_EFFECTS = 16;

/** @returns path of the event device which belongs to the uinput device */
std::string findDevicePath(int device)
{
    char name[64] = {};
    if (::ioctl(device, UI_GET_SYSNAME(sizeof(name) - 1), name) < 0)
        return "";
    std::error_code error;
    const std::filesystem::path directory = std::filesystem::path("/sys/devices/virtual/input") / name;
    for (std::filesystem::directory_iterator it(directory, error), end; !error && it != end; it.increment(error))
    {
        const std::string file = it->path().filename().string();
        if (file.compare(0, 5, "event") == 0)
            return "/dev/input/" + file;
    }
    return "";
}

RumbleMixer::Effect convert(const ff_effect &effect)
{
    RumbleMixer::Effect result;
    result.length = effect.replay.length;
    result.delay = effect.replay.delay;
    if (effect.type == FF_RUMBLE)
    {
        result.level = {effect.u.rumble.strong_magnitude, effect.u.rumble.weak_magnitude};
    } else if (effect.type == FF_PERIODIC)
    {
        const int level = std::min(std::abs(static_cast<int>(effect.u.periodic.magnitude)) * 2, 65535);
        result.level = {level, level};
    }
    return result;
}

} // namespace

UInputPad::UInputPad()
    : m_device(openUInput(O_RDWR))
{
    try
    {
        create();
    } catch (...)
    {
        ::close(m_device);
        throw;
    }
}

UInputPad::~UInputPad()
{
    ::ioctl(m_device, UI_DEV_DESTROY);
    ::close(m_device);
}

/** All properties are identical to the driver of the real controller, games use them for detection. */
void UInputPad::create()
{
    enableUInput(m_device, UI_SET_EVBIT, {EV_KEY, EV_ABS, EV_FF, EV_SYN});
    for (const int button : BUTTONS)
        enableUInput(m_device, UI_SET_KEYBIT, {button});
    enableUInput(m_device, UI_SET_FFBIT, {FF_RUMBLE, FF_PERIODIC, FF_SQUARE, FF_TRIANGLE, FF_SINE, FF_GAIN});

    uinput_user_dev description = {};
    std::strncpy(description.name, "Microsoft X-Box 360 pad", UINPUT_MAX_NAME_SIZE - 1);
    description.id.bustype = BUS_USB;
    description.id.vendor = PAD_VENDOR;
    description.id.product = PAD_PRODUCT;
    description.id.version = PAD_VERSION;
    description.ff_effects_max = MAX_EFFECTS;
    for (std::size_t i = 0; i < PadAxisCount; i++)
    {
        const int axis = AXES[i];
        enableUInput(m_device, UI_SET_ABSBIT, {axis});
        const bool stick = i <= PadRightY;
        const bool trigger = i == PadLeftTrigger || i == PadRightTrigger;
        description.absmin[axis] = stick ? -32768 : trigger ? 0 : -1;
        description.absmax[axis] = stick ? 32767 : trigger ? PAD_TRIGGER_MAX : 1;
        description.absfuzz[axis] = stick ? 16 : 0;
        description.absflat[axis] = stick ? 128 : 0;
    }
    if (::write(m_device, &description, sizeof(description)) != static_cast<ssize_t>(sizeof(description)) ||
        ::ioctl(m_device, UI_DEV_CREATE) < 0)
        throw std::runtime_error("Could not create the virtual Xbox controller: " + std::string(std::strerror(errno)));
    m_path = findDevicePath(m_device);
}

void UInputPad::send(const PadState &state)
{
    std::vector<input_event> events;
    const auto add = [&](int type, int code, int value) {
        input_event event = {};
        event.type = static_cast<unsigned short>(type);
        event.code = static_cast<unsigned short>(code);
        event.value = value;
        events.push_back(event);
    };
    for (std::size_t i = 0; i < PadButtonCount; i++)
    {
        if (state.buttons[i] != m_state.buttons[i])
            add(EV_KEY, BUTTONS[i], state.buttons[i]);
    }
    for (std::size_t i = 0; i < PadAxisCount; i++)
    {
        if (state.axes[i] != m_state.axes[i])
            add(EV_ABS, AXES[i], state.axes[i]);
    }
    if (events.empty())
        return;
    add(EV_SYN, SYN_REPORT, 0);

    m_state = state;
    const ssize_t size = static_cast<ssize_t>(events.size() * sizeof(input_event));
    if (::write(m_device, events.data(), static_cast<std::size_t>(size)) != size)
        logMessage(LogLevel::Error, "Could not send event: " + std::string(std::strerror(errno)));
}

void UInputPad::poll(Millis now)
{
    input_event event = {};
    while (::read(m_device, &event, sizeof(event)) == static_cast<ssize_t>(sizeof(event)))
    {
        // The game is blocked until an upload or erase request has been answered
        if (event.type == EV_UINPUT && event.code == UI_FF_UPLOAD)
            upload(event.value);
        else if (event.type == EV_UINPUT && event.code == UI_FF_ERASE)
            erase(event.value);
        else if (event.type == EV_FF && event.code == FF_GAIN)
            m_mixer.setGain(event.value);
        else if (event.type == EV_FF)
            m_mixer.play(event.code, event.value, now);
    }
}

void UInputPad::upload(int request)
{
    uinput_ff_upload upload = {};
    upload.request_id = static_cast<__u32>(request);
    if (::ioctl(m_device, UI_BEGIN_FF_UPLOAD, &upload) < 0)
        return;
    m_mixer.upload(upload.effect.id, convert(upload.effect));
    upload.retval = 0;
    ::ioctl(m_device, UI_END_FF_UPLOAD, &upload);
}

void UInputPad::erase(int request)
{
    uinput_ff_erase erase = {};
    erase.request_id = static_cast<__u32>(request);
    if (::ioctl(m_device, UI_BEGIN_FF_ERASE, &erase) < 0)
        return;
    m_mixer.erase(static_cast<int>(erase.effect_id));
    erase.retval = 0;
    ::ioctl(m_device, UI_END_FF_ERASE, &erase);
}

} // namespace amx
