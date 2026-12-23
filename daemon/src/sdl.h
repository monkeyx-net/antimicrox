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

#include <SDL.h>
#include <string>

#define ANTIMICROX_SDL_FUNCTIONS(X)                                                                                         \
    X(GameControllerAddMappingsFromRW)                                                                                      \
    X(GameControllerClose)                                                                                                  \
    X(GameControllerGetButton)                                                                                              \
    X(GameControllerGetButtonFromString)                                                                                    \
    X(GameControllerGetJoystick)                                                                                            \
    X(GameControllerNameForIndex)                                                                                           \
    X(GameControllerOpen)                                                                                                   \
    X(GetError)                                                                                                             \
    X(GetVersion)                                                                                                           \
    X(Init)                                                                                                                 \
    X(IsGameController)                                                                                                     \
    X(JoystickClose)                                                                                                        \
    X(JoystickGetAxisInitialState)                                                                                          \
    X(JoystickGetButton)                                                                                                    \
    X(JoystickGetDeviceGUID)                                                                                                \
    X(JoystickGetDeviceProduct)                                                                                             \
    X(JoystickGetDeviceProductVersion)                                                                                      \
    X(JoystickGetDeviceVendor)                                                                                              \
    X(JoystickGetGUIDString)                                                                                                \
    X(JoystickInstanceID)                                                                                                   \
    X(JoystickNameForIndex)                                                                                                 \
    X(JoystickNumAxes)                                                                                                      \
    X(JoystickOpen)                                                                                                         \
    X(JoystickRumble)                                                                                                       \
    X(JoystickUpdate)                                                                                                       \
    X(NumJoysticks)                                                                                                         \
    X(PollEvent)                                                                                                            \
    X(Quit)                                                                                                                 \
    X(RWFromFile)                                                                                                           \
    X(SetHint)                                                                                                              \
    X(SetMainReady)

/**
 * @brief Functions of SDL, always use them instead of the ones with the prefix SDL_.
 *
 * They belong to the SDL this program was linked with. If it was built with
 * BUNDLED_SDL this is a copy inside of the program and useSystemSdl() replaces
 * them with the functions of the system.
 */
namespace amx::sdl {

#define ANTIMICROX_DECLARE(name) extern decltype(&::SDL_##name) name;
ANTIMICROX_SDL_FUNCTIONS(ANTIMICROX_DECLARE)
#undef ANTIMICROX_DECLARE

/** Null before SDL 2.24 */
extern const char *(*JoystickPathForIndex)(int);

/** @returns true if this program contains a copy of SDL */
bool isBundled();

/**
 * @brief Has to be called before any other function.
 * @returns false if the system has no suitable SDL, the current one is used further on
 */
bool useSystemSdl(std::string &error);

/** @returns for example "2.0.10" */
std::string version();

} // namespace amx::sdl
