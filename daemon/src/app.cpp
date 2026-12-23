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

#include "app.h"
#include "device.h"
#include "gptkdevice.h"
#include "grab.h"
#include "log.h"

#include <algorithm>
#include <cstdlib>
#include <dlfcn.h>
#include <fstream>
#include <glob.h>
#include <sstream>
#include <stdexcept>

namespace amx {

namespace {

/** Interval to look for new controllers while none is connected */
const int IDLE_POLL_RATE = 500;

std::string joystickGuid(SDL_JoystickGUID guid)
{
    char text[33];
    SDL_JoystickGetGUIDString(guid, text, sizeof(text));
    return text;
}

ControllerInfo describe(int index)
{
    const bool gameController = SDL_IsGameController(index) == SDL_TRUE;
    const char *name = gameController ? SDL_GameControllerNameForIndex(index) : SDL_JoystickNameForIndex(index);
    return {index + 1, name ? name : "Unknown controller", joystickGuid(SDL_JoystickGetDeviceGUID(index)), gameController};
}

bool matches(const Assignment &assignment, const ControllerInfo &info)
{
    return assignment.controller.empty() || assignment.controller == std::to_string(info.index) ||
           assignment.controller == info.name || assignment.controller == info.guid;
}

/** @brief Reads the resolution of the first connected display, works without any display server. */
bool detectScreenSize(int &width, int &height)
{
    glob_t files = {};
    bool found = false;
    if (::glob("/sys/class/drm/card*-*/modes", 0, nullptr, &files) == 0)
    {
        for (std::size_t i = 0; i < files.gl_pathc && !found; i++)
        {
            std::ifstream modes(files.gl_pathv[i]);
            char separator = '\0';
            found = (modes >> width >> separator >> height) && separator == 'x' && width > 0 && height > 0;
        }
    }
    ::globfree(&files);
    return found;
}

/** @returns SDL index of the button or -1 */
int findButton(const std::string &name, bool gameController)
{
    if (!gameController)
    {
        const bool isNumber = !name.empty() && name.size() < 4 && name.find_first_not_of("0123456789") == std::string::npos;
        return isNumber ? std::atoi(name.c_str()) - 1 : -1;
    }

    static const std::map<std::string, std::string> ALIASES = {
        {"select", "back"}, {"l1", "leftshoulder"}, {"r1", "rightshoulder"}, {"l3", "leftstick"}, {"r3", "rightstick"}};
    const auto alias = ALIASES.find(name);
    return SDL_GameControllerGetButtonFromString(alias == ALIASES.end() ? name.c_str() : alias->second.c_str());
}

} // namespace

std::vector<std::string> parseHotkey(const std::string &text)
{
    std::vector<std::string> result;
    std::stringstream stream(text + "+");
    std::string name;
    while (std::getline(stream, name, '+'))
    {
        if (findButton(name, true) < 0 && findButton(name, false) < 0)
            throw std::invalid_argument("Unknown button \"" + name + "\" in hotkey, use for example back+start");
        result.push_back(name);
    }
    return result;
}

void App::initialize(const std::string &mappings)
{
    SDL_SetMainReady();
    SDL_SetHint("SDL_JOYSTICK_ALLOW_BACKGROUND_EVENTS", "1");
    SDL_SetHint("SDL_NO_SIGNAL_HANDLERS", "1");
    if (SDL_Init(SDL_INIT_JOYSTICK | SDL_INIT_GAMECONTROLLER) != 0)
        throw std::runtime_error("Could not initialize SDL: " + std::string(SDL_GetError()));

    if (!mappings.empty() && SDL_GameControllerAddMappingsFromFile(mappings.c_str()) < 0)
        logMessage(LogLevel::Warning, "Could not load controller mappings: " + std::string(SDL_GetError()));
}

std::vector<ControllerInfo> App::listControllers()
{
    std::vector<ControllerInfo> result;
    SDL_JoystickUpdate();
    for (int i = 0; i < SDL_NumJoysticks(); i++)
        result.push_back(describe(i));
    return result;
}

App::App(const Options &options, Output &output)
    : m_options(options)
    , m_context(output)
{
    bool hidesControllers = m_options.grab;
    // Report mistakes now and not when a controller is connected
    for (const Assignment &assignment : m_options.assignments)
    {
        std::vector<std::string> warnings;
        if (isGptkFile(assignment.profile))
        {
            const GptkConfig config = loadGptkConfig(assignment.profile);
            warnings = config.warnings;
            hidesControllers |= config.usesPad;
        } else
        {
            warnings = loadProfile(assignment.profile).warnings;
        }
        for (const std::string &warning : warnings)
            logMessage(LogLevel::Warning, assignment.profile + ": " + warning);
    }

    m_context.mouse.setRefreshInterval(m_options.mouseRate);
    int width = m_options.screenWidth;
    int height = m_options.screenHeight;
    if ((width > 0 && height > 0) || detectScreenSize(width, height))
        m_context.mouse.setScreenSize(width, height);

    // HIDAPI bypasses the input devices of the kernel, they could not be reserved
    if (hidesControllers)
        SDL_SetHint("SDL_JOYSTICK_HIDAPI", "0");
    initialize(m_options.mappings);
}

App::~App()
{
    for (auto &item : m_controllers)
    {
        item.second.device.reset(); // releases all keys
        if (item.second.gameController)
            SDL_GameControllerClose(item.second.gameController);
        else
            SDL_JoystickClose(item.second.joystick);
    }
    SDL_Quit();
}

void App::addController(int index)
{
    const ControllerInfo info = describe(index);
    if (info.name.compare(0, 11, "antimicrox ") == 0)
        return; // own virtual device
    if (isOwnPad(index))
        return;

    const auto assignment = std::find_if(m_options.assignments.begin(), m_options.assignments.end(),
                                         [&](const Assignment &candidate) { return matches(candidate, info); });
    if (assignment == m_options.assignments.end())
    {
        logMessage(LogLevel::Info, "No profile for " + info.name);
        return;
    }

    try
    {
        const bool wanted = isGptkFile(assignment->profile) || loadProfile(assignment->profile).gameController;
        if (wanted && !info.gameController)
        {
            logMessage(LogLevel::Error, assignment->profile +
                                            " needs a controller with known mapping, but SDL has none for " + info.name +
                                            " (GUID " + info.guid + "). Provide one with --mappings");
            return;
        }

        const InputGrabber grabber;
        Controller controller;
        controller.name = info.name;
        controller.guid = info.guid;
        if (wanted)
        {
            controller.gameController = SDL_GameControllerOpen(index);
            controller.joystick = SDL_GameControllerGetJoystick(controller.gameController);
        } else
        {
            controller.joystick = SDL_JoystickOpen(index);
        }
        if (!controller.joystick)
        {
            logMessage(LogLevel::Error, "Could not open " + info.name + ": " + SDL_GetError());
            return;
        }

        const SDL_JoystickID id = SDL_JoystickInstanceID(controller.joystick);
        if (m_controllers.count(id) == 0 && setProfile(controller, assignment->profile, m_options.startSet))
        {
            resolveQuitHotkey(controller);
            // Games would receive everything twice if they see both controllers
            if (m_options.grab || controller.device->pad())
                controller.grabbed = grabber.grab(controller.name);
            controller.wakesUp = grabber.hasNewDevice();
            m_controllers[id] = std::move(controller);
            updateDescriptors();
            return;
        }
        // Closing only decreases the usage counter if it was already open
        if (controller.gameController)
            SDL_GameControllerClose(controller.gameController);
        else
            SDL_JoystickClose(controller.joystick);
    } catch (const std::exception &error)
    {
        logMessage(LogLevel::Error, error.what());
    }
}

bool App::setProfile(Controller &controller, std::string path, int startSet)
{
    try
    {
        // Read the file before the current profile gets removed, it could be invalid
        std::unique_ptr<GptkConfig> config;
        Profile profile;
        if (isGptkFile(path))
            config = std::make_unique<GptkConfig>(loadGptkConfig(path));
        else
            profile = loadProfile(path);
        const bool wanted = config || profile.gameController;
        if (wanted != (controller.gameController != nullptr))
        {
            logMessage(LogLevel::Error, path + " was created for a different type of controller");
            return false;
        }

        // The current device is still needed if this fails
        std::unique_ptr<Mapper> device;
        if (config)
            device = std::make_unique<GptkDevice>(m_context, std::move(*config));
        else
            device = std::make_unique<Device>(m_context, std::move(profile), startSet, controller.guid);
        if (device->pad())
        {
            m_unknownPads++;
            if (controller.device && !controller.grabbed)
                logMessage(LogLevel::Warning, "Restart antimicroxd to hide " + controller.name + " from other programs");
        }
        controller.device = std::move(device); // releases all keys of the previous one
        if (!controller.gameController)
        {
            for (int i = 0; i < SDL_JoystickNumAxes(controller.joystick); i++)
            {
                Sint16 value = 0;
                if (SDL_JoystickGetAxisInitialState(controller.joystick, i, &value))
                    controller.device->setInitialAxis(i, value);
            }
        }
        logMessage(LogLevel::Info, "Using " + path + " for " + controller.name);
        return true;
    } catch (const std::exception &error)
    {
        logMessage(LogLevel::Error, error.what());
        return false;
    }
}

/** The virtual controller looks like a real one, using it as input would cause an endless loop. */
bool App::isOwnPad(int index)
{
    if (SDL_JoystickGetDeviceVendor(index) != PAD_VENDOR || SDL_JoystickGetDeviceProduct(index) != PAD_PRODUCT ||
        SDL_JoystickGetDeviceProductVersion(index) != PAD_VERSION)
        return false;

#if SDL_VERSION_ATLEAST(2, 24, 0)
    const char *path = SDL_JoystickPathForIndex(index);
#else
    // Available since SDL 2.24. Searching for it allows to use the same binary with older versions.
    using PathForIndex = const char *(*)(int);
    static const auto pathForIndex = reinterpret_cast<PathForIndex>(::dlsym(RTLD_DEFAULT, "SDL_JoystickPathForIndex"));
    const char *path = pathForIndex ? pathForIndex(index) : nullptr;
#endif
    if (path)
    {
        bool complete = true;
        for (const auto &item : m_controllers)
        {
            const VirtualPad *pad = item.second.device->pad();
            if (pad && pad->devicePath() == path)
                return true;
            complete = complete && (!pad || !pad->devicePath().empty());
        }
        if (complete)
            return false;
    }
    // Old versions of SDL or the kernel do not provide the path, the next new one should be ours
    if (m_unknownPads == 0)
        return false;
    m_unknownPads--;
    return true;
}

void App::updateDescriptors()
{
    m_inputDescriptors.clear();
    for (const int descriptor : openDescriptors(EVENT_DEVICES))
    {
        if (!isMotionSensor(descriptor))
            m_inputDescriptors.push_back(descriptor);
    }
}

void App::updateRumble(Controller &controller)
{
    // SDL needs a duration, so the request is repeated until the game stops the effect
    const Millis DURATION = 1000;
    const VirtualPad *pad = controller.device->pad();
    const Rumble rumble = pad ? pad->rumble(m_context.now) : Rumble();
    const bool active = rumble.strong > 0 || rumble.weak > 0;
    if (rumble == controller.rumble && (!active || m_context.now < controller.rumbleRefresh))
        return;
    SDL_JoystickRumble(controller.joystick, static_cast<Uint16>(rumble.strong), static_cast<Uint16>(rumble.weak),
                       active ? static_cast<Uint32>(DURATION) : 0);
    controller.rumble = rumble;
    controller.rumbleRefresh = active ? m_context.now + DURATION / 2 : NEVER;
}

void App::resolveQuitHotkey(Controller &controller) const
{
    for (const std::string &name : m_options.quitHotkey)
    {
        const int button = findButton(name, controller.gameController != nullptr);
        if (button < 0)
        {
            controller.quitHotkey.clear();
            logMessage(LogLevel::Warning, "The quit hotkey is not available for " + controller.name + ", " +
                                              (controller.gameController ? "use button names" : "use button numbers"));
            return;
        }
        controller.quitHotkey.push_back(button);
    }
}

bool App::isQuitHotkeyPressed(const Controller &controller)
{
    return !controller.quitHotkey.empty() &&
           std::all_of(controller.quitHotkey.begin(), controller.quitHotkey.end(), [&](int button) {
               if (controller.gameController)
                   return SDL_GameControllerGetButton(controller.gameController,
                                                      static_cast<SDL_GameControllerButton>(button)) == 1;
               return SDL_JoystickGetButton(controller.joystick, button) == 1;
           });
}

void App::removeController(SDL_JoystickID id)
{
    const auto it = m_controllers.find(id);
    if (it == m_controllers.end())
        return;
    logMessage(LogLevel::Info, "Disconnected " + it->second.name);
    it->second.device.reset();
    if (it->second.gameController)
        SDL_GameControllerClose(it->second.gameController);
    else
        SDL_JoystickClose(it->second.joystick);
    m_controllers.erase(it);
    updateDescriptors();
}

void App::reloadProfiles()
{
    for (auto &item : m_controllers)
        setProfile(item.second, item.second.device->path(), item.second.device->currentSet());
}

/**
 * SDL sends joystick events for opened game controllers as well.
 * @returns nullptr if the event has to be ignored
 */
Mapper *App::find(SDL_JoystickID id, bool gameController)
{
    const auto it = m_controllers.find(id);
    if (it == m_controllers.end() || (it->second.gameController != nullptr) != gameController)
        return nullptr;
    return it->second.device.get();
}

bool App::processEvents()
{
    bool received = false;
    SDL_Event event;
    while (SDL_PollEvent(&event))
    {
        received = true;
        switch (event.type)
        {
        case SDL_JOYDEVICEADDED:
            addController(event.jdevice.which);
            break;
        case SDL_JOYDEVICEREMOVED:
            removeController(event.jdevice.which);
            break;
        case SDL_CONTROLLERBUTTONDOWN:
        case SDL_CONTROLLERBUTTONUP:
            if (Mapper *device = find(event.cbutton.which, true))
                device->button(event.cbutton.button, event.cbutton.state == SDL_PRESSED);
            break;
        case SDL_CONTROLLERAXISMOTION:
            if (Mapper *device = find(event.caxis.which, true))
                device->axis(event.caxis.axis, event.caxis.value);
            break;
        case SDL_JOYBUTTONDOWN:
        case SDL_JOYBUTTONUP:
            if (Mapper *device = find(event.jbutton.which, false))
                device->button(event.jbutton.button, event.jbutton.state == SDL_PRESSED);
            break;
        case SDL_JOYAXISMOTION:
            if (Mapper *device = find(event.jaxis.which, false))
                device->axis(event.jaxis.axis, event.jaxis.value);
            break;
        case SDL_JOYHATMOTION:
            if (Mapper *device = find(event.jhat.which, false))
                device->hat(event.jhat.hat, event.jhat.value);
            break;
        default:
            break;
        }
    }
    return received;
}

void App::update(Millis now)
{
    m_context.now = now;
    // Data that SDL does not read would wake us up all the time
    const bool received = processEvents();
    m_ignoreInputDescriptors = m_wokenByInput && !received;
    m_wokenByInput = false;
    for (auto &item : m_controllers)
    {
        m_quitRequested = m_quitRequested || isQuitHotkeyPressed(item.second);
        item.second.device->flush();
        item.second.device->poll();
        const std::string profile = item.second.device->takeProfileRequest();
        if (!profile.empty())
            setProfile(item.second, profile, 0);
        updateRumble(item.second);
    }
    m_context.poll();
}

void App::wait()
{
    std::vector<int> descriptors;
    if (!m_ignoreInputDescriptors)
        descriptors = m_inputDescriptors;
    for (const auto &item : m_controllers)
    {
        const VirtualPad *pad = item.second.device->pad();
        if (pad && pad->descriptor() >= 0)
            descriptors.push_back(pad->descriptor());
    }
    m_wokenByInput = waitForInput(descriptors, waitTime());
}

int App::waitTime() const
{
    // New controllers are only noticed by looking for them
    int limit = m_ignoreInputDescriptors ? m_options.pollRate : IDLE_POLL_RATE;
    Millis next = m_context.deadline();
    for (const auto &item : m_controllers)
    {
        next = std::min({next, item.second.device->deadline(), item.second.rumbleRefresh});
        if (!item.second.wakesUp)
            limit = m_options.pollRate;
    }
    if (next == NEVER)
        return limit;
    return static_cast<int>(std::clamp<Millis>(next - m_context.now, 1, limit));
}

} // namespace amx
