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

#include "sdl.h"

#include <dlfcn.h>

namespace amx::sdl {

#define ANTIMICROX_DEFINE(name) decltype(&::SDL_##name) name = ::SDL_##name;
ANTIMICROX_SDL_FUNCTIONS(ANTIMICROX_DEFINE)
#undef ANTIMICROX_DEFINE

#if SDL_VERSION_ATLEAST(2, 24, 0)
const char *(*JoystickPathForIndex)(int) = ::SDL_JoystickPathForIndex;
#else
const char *(*JoystickPathForIndex)(int) = nullptr;
#endif

bool isBundled()
{
#ifdef ANTIMICROX_BUNDLED_SDL
    return true;
#else
    return false;
#endif
}

bool useSystemSdl(std::string &error)
{
    // Never closed, the functions are used until the program exits
    void *library = ::dlopen("libSDL2-2.0.so.0", RTLD_NOW | RTLD_LOCAL);
    if (!library)
    {
        const char *reason = ::dlerror();
        error = reason ? reason : "unknown error";
        return false;
    }

    // Replace either all functions or none
#define ANTIMICROX_FIND(name)                                                                                               \
    const auto new##name = reinterpret_cast<decltype(name)>(::dlsym(library, "SDL_" #name));                                \
    if (!new##name)                                                                                                         \
    {                                                                                                                       \
        error = "SDL_" #name " is missing, the version is too old";                                                         \
        ::dlclose(library);                                                                                                 \
        return false;                                                                                                       \
    }
    ANTIMICROX_SDL_FUNCTIONS(ANTIMICROX_FIND)
#undef ANTIMICROX_FIND

#define ANTIMICROX_REPLACE(name) name = new##name;
    ANTIMICROX_SDL_FUNCTIONS(ANTIMICROX_REPLACE)
#undef ANTIMICROX_REPLACE
    JoystickPathForIndex = reinterpret_cast<decltype(JoystickPathForIndex)>(::dlsym(library, "SDL_JoystickPathForIndex"));
    return true;
}

std::string version()
{
    SDL_version number = {};
    GetVersion(&number);
    return std::to_string(number.major) + "." + std::to_string(number.minor) + "." + std::to_string(number.patch);
}

} // namespace amx::sdl
