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

#include "context.h"
#include "gptkconfig.h"
#include "mapper.h"

#include <SDL.h>
#include <map>
#include <memory>
#include <string>
#include <vector>

namespace amx {

/** @brief Profile and the controller it is used for. */
struct Assignment
{
    std::string profile;
    /** Index (starting with 1), name or GUID, empty for all controllers */
    std::string controller;
};

struct Options
{
    std::vector<Assignment> assignments;
    int startSet = 0;
    /** Only for files of gptokeyb2 */
    GptkEnvironment gptk;
    int pollRate = 10;
    int mouseRate = 5;
    int screenWidth = 0;
    int screenHeight = 0;
    std::string mappings;
    /** Hide used controllers from other programs */
    bool grab = false;
    /** Buttons that quit the application if they are pressed together, see parseHotkey() */
    std::vector<std::string> quitHotkey;
};

struct ControllerInfo
{
    int index;
    std::string name;
    std::string guid;
    bool gameController;
};

/**
 * @brief Splits a hotkey like "back+start" or "7+8".
 * Game controllers use the names of SDL, joysticks the button numbers of AntiMicroX.
 * @throws std::invalid_argument if a button is unknown
 */
std::vector<std::string> parseHotkey(const std::string &text);

/** @brief Connects the controllers provided by SDL with the mapping devices. */
class App
{
  public:
    /** @throws std::runtime_error if SDL can not be used or a profile is invalid */
    App(const Options &options, Output &output);
    ~App();

    App(const App &) = delete;
    App &operator=(const App &) = delete;

    /** @brief Processes all pending input and the resulting output. */
    void update(Millis now);
    /** @returns time in milliseconds until the next update */
    int waitTime() const;
    /** @brief Sleeps until the next update or until there is new input. */
    void wait();

    /** @returns true if the quit hotkey was pressed */
    bool quitRequested() const { return m_quitRequested; }

    void reloadProfiles();
    std::size_t deviceCount() const { return m_controllers.size(); }

    static void initialize(const std::string &mappings);
    static std::vector<ControllerInfo> listControllers();

  private:
    struct Controller
    {
        SDL_Joystick *joystick = nullptr;
        SDL_GameController *gameController = nullptr;
        std::string name;
        std::string guid;
        std::unique_ptr<Mapper> device;
        /** False if the controller has to be checked regularly, for example with HIDAPI */
        bool wakesUp = false;
        /** True if other programs do not receive its input */
        bool grabbed = false;
        Rumble rumble;
        Millis rumbleRefresh = NEVER;
        /** SDL indexes of the buttons, empty if the hotkey is not available */
        std::vector<int> quitHotkey;
    };

    /** @returns true if there was at least one event */
    bool processEvents();
    void updateRumble(Controller &controller);
    bool isOwnPad(int index);
    void updateDescriptors();
    void resolveQuitHotkey(Controller &controller) const;
    static bool isQuitHotkeyPressed(const Controller &controller);
    void addController(int index);
    void removeController(SDL_JoystickID id);
    /** @param path copied, it usually belongs to the profile that gets replaced */
    bool setProfile(Controller &controller, std::string path, int startSet);
    Mapper *find(SDL_JoystickID id, bool gameController);

    Options m_options;
    Context m_context;
    bool m_quitRequested = false;
    /** Virtual controllers that were created, but not reported by SDL yet */
    int m_unknownPads = 0;
    std::vector<int> m_inputDescriptors;
    bool m_ignoreInputDescriptors = false;
    bool m_wokenByInput = false;
    std::map<SDL_JoystickID, Controller> m_controllers;
};

} // namespace amx
