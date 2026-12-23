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
#include "gptkconfig.h"
#include "log.h"
#include "process.h"
#include "profile.h"
#include "sdl.h"
#include "traceoutput.h"
#include "uinputoutput.h"

#include <algorithm>
#include <cerrno>
#include <chrono>
#include <csignal>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <getopt.h>
#include <stdexcept>
#include <unistd.h>

#ifndef ANTIMICROX_VERSION
    #define ANTIMICROX_VERSION "unknown"
#endif
#ifndef ANTIMICROX_MAPPINGS
    #define ANTIMICROX_MAPPINGS ""
#endif

using namespace amx;

namespace {

/** Time for the closed program to save its data, in milliseconds */
const int CLOSE_TIMEOUT = 5000;

volatile std::sig_atomic_t quitRequested = 0;
volatile std::sig_atomic_t reloadRequested = 0;

void handleSignal(int number)
{
    if (number == SIGHUP)
        reloadRequested = 1;
    else
        quitRequested = 1;
}

void installSignalHandlers()
{
    struct sigaction action = {};
    action.sa_handler = handleSignal;
    for (const int number : {SIGINT, SIGTERM, SIGHUP})
        sigaction(number, &action, nullptr);
}

Millis currentTime()
{
    using namespace std::chrono;
    return duration_cast<milliseconds>(steady_clock::now().time_since_epoch()).count();
}

void printHelp()
{
    std::puts("Usage: antimicroxd [options] [profile]\n"
              "Maps gamepad input to keyboard and mouse events. Uses AntiMicroX profiles\n"
              "and configuration files of gptokeyb and gptokeyb2.\n"
              "\n"
              "  -p, --profile FILE            Profile to use, can be repeated\n"
              "  -c, --profile-controller ID   Use the preceding profile only for the controller\n"
              "                                with this index (see --list), name or GUID\n"
              "  -x, --xbox                    Use a virtual Xbox 360 controller instead of a profile\n"
              "  -s, --startSet NUMBER         Set to start with (1-8)\n"
              "  -m, --mappings FILE           SDL game controller mappings (gamecontrollerdb.txt)\n"
              "  -g, --grab                    Hide used controllers from other programs\n"
              "  -q, --quit-program NAME       Close this program and quit with Start + Select\n"
              "      --quit-hotkey BUTTONS     Use other buttons to quit, for example guide or\n"
              "                                l1+r1+start, works without --quit-program as well\n"
              "      --game NAME               Use the sections [config:NAME] of gptokeyb2 files, default\n"
              "                                is the program of --quit-program\n"
              "      --global-config FILE      Overrides settings of all gptokeyb2 files or none, default\n"
              "                                is ~/.config/gptokeyb2.ini\n"
              "      --text-input              Start + Down opens a text input (only gptokeyb files)\n"
              "      --text-preset TEXT        Start + Left types this text, Start + Right enter\n"
              "      --bundled-sdl             Use the SDL inside of this program instead of the one of\n"
              "                                the system, needs less memory\n"
              "      --screen WxH              Screen size used by the spring mouse mode\n"
              "      --poll-rate MS            Time between checks of controllers that do not report\n"
              "                                new input on their own (1-100, default 10)\n"
              "      --mouse-rate MS           Time between mouse movements (1-100, default 5)\n"
              "  -n, --dry-run                 Print events instead of sending them\n"
              "  -l, --list                    List connected controllers and exit\n"
              "      --check FILE              Check if a profile can be used and exit\n"
              "      --log-level LEVEL         none, error, warn, info or debug\n"
              "  -h, --help                    Show this help\n"
              "  -v, --version                 Show the version\n"
              "\n"
              "Signals: SIGHUP reloads the profiles, SIGINT and SIGTERM release all keys and quit.");
}

int parseNumber(const char *text, const char *option, int minimum, int maximum)
{
    char *end = nullptr;
    const long value = std::strtol(text, &end, 10);
    if (end == text || *end != '\0' || value < minimum || value > maximum)
        throw std::invalid_argument("--" + std::string(option) + " needs a number from " + std::to_string(minimum) + " to " +
                                    std::to_string(maximum));
    return static_cast<int>(value);
}

/** @param option Value of --global-config or an empty string */
std::string findGlobalConfig(const std::string &option)
{
    if (option == "none")
        return "";
    if (!option.empty())
        return option;
    const char *home = std::getenv("HOME");
    const std::string path = std::string(home ? home : "") + "/.config/gptokeyb2.ini";
    return home && access(path.c_str(), R_OK) == 0 ? path : "";
}

/** @brief Reads the variables which are used by gptokeyb and gptokeyb2 for text input. */
void readTextVariables(GptkEnvironment &environment)
{
    const auto isEnabled = [](const char *name) {
        const char *value = std::getenv(name);
        return value && *value != '\0' && std::strchr("YyTt1", *value);
    };
    environment.textInput = environment.textInput || isEnabled("TEXTINPUTINTERACTIVE");
    environment.textCapitals = !isEnabled("TEXTINPUTNOAUTOCAPITALS");
    if (isEnabled("TEXTINPUTNUMBERSONLY"))
        environment.textCharacters = "digits";
    else if (isEnabled("TEXTINPUTADDEXTRASYMBOLS"))
        environment.textCharacters = "full";
    const char *preset = std::getenv("TEXTINPUTPRESET");
    if (preset && environment.textPreset.empty())
        environment.textPreset = preset;
}

LogLevel parseLogLevel(const std::string &name)
{
    if (name == "none")
        return LogLevel::None;
    if (name == "error")
        return LogLevel::Error;
    if (name == "warn")
        return LogLevel::Warning;
    if (name == "info")
        return LogLevel::Info;
    if (name == "debug")
        return LogLevel::Debug;
    throw std::invalid_argument("Unknown log level \"" + name + "\"");
}

int checkProfile(const std::string &path, const GptkEnvironment &environment)
{
    if (isGptkFile(path))
    {
        const GptkConfig config = loadGptkConfig(path, environment);
        std::printf("%s: valid %s configuration\n", path.c_str(), config.classic ? "gptokeyb" : "gptokeyb2");
        if (!config.classic && !environment.globalFile.empty())
            std::printf("  global settings: %s\n", environment.globalFile.c_str());
        if (!config.classic && !environment.game.empty())
            std::printf("  game: %s\n", environment.game.c_str());
        for (const std::string &warning : config.warnings)
            std::printf("  warning: %s\n", warning.c_str());
        return EXIT_SUCCESS;
    }

    const Profile profile = loadProfile(path);
    std::printf("%s: valid %s profile\n", path.c_str(), profile.gameController ? "game controller" : "joystick");
    for (const std::string &warning : profile.warnings)
        std::printf("  warning: %s\n", warning.c_str());
    return EXIT_SUCCESS;
}

int listControllers(const std::string &mappings)
{
    App::initialize(mappings);
    const std::vector<ControllerInfo> controllers = App::listControllers();
    for (const ControllerInfo &info : controllers)
        std::printf("%d: %s\n   GUID: %s\n   Type: %s\n", info.index, info.name.c_str(), info.guid.c_str(),
                    info.gameController ? "game controller" : "joystick");
    if (controllers.empty())
        std::puts("No controllers found");
    sdl::Quit();
    return EXIT_SUCCESS;
}

/** @returns true if the quit hotkey was used */
bool run(const Options &options, bool dryRun)
{
    std::unique_ptr<Output> output;
    if (dryRun)
        output = std::make_unique<TraceOutput>();
    else
        output = std::make_unique<UInputOutput>();

    App app(options, *output);
    installSignalHandlers();

    while (!quitRequested && !app.quitRequested())
    {
        if (reloadRequested)
        {
            reloadRequested = 0;
            app.reloadProfiles();
        }
        app.update(currentTime());
        app.wait();
    }
    return app.quitRequested();
}

int parseAndRun(int argc, char **argv)
{
    enum LongOption
    {
        Screen = 256,
        PollRate,
        MouseRate,
        Check,
        Level,
        QuitHotkey,
        BundledSdl,
        Game,
        GlobalConfig,
        TextInput,
        TextPreset
    };
    static const option LONG_OPTIONS[] = {{"profile", required_argument, nullptr, 'p'},
                                          {"profile-controller", required_argument, nullptr, 'c'},
                                          {"xbox", no_argument, nullptr, 'x'},
                                          {"startSet", required_argument, nullptr, 's'},
                                          {"mappings", required_argument, nullptr, 'm'},
                                          {"grab", no_argument, nullptr, 'g'},
                                          {"quit-program", required_argument, nullptr, 'q'},
                                          {"quit-hotkey", required_argument, nullptr, QuitHotkey},
                                          {"game", required_argument, nullptr, Game},
                                          {"text-input", no_argument, nullptr, TextInput},
                                          {"text-preset", required_argument, nullptr, TextPreset},
                                          {"global-config", required_argument, nullptr, GlobalConfig},
                                          {"bundled-sdl", no_argument, nullptr, BundledSdl},
                                          {"screen", required_argument, nullptr, Screen},
                                          {"poll-rate", required_argument, nullptr, PollRate},
                                          {"mouse-rate", required_argument, nullptr, MouseRate},
                                          {"dry-run", no_argument, nullptr, 'n'},
                                          {"list", no_argument, nullptr, 'l'},
                                          {"check", required_argument, nullptr, Check},
                                          {"log-level", required_argument, nullptr, Level},
                                          {"help", no_argument, nullptr, 'h'},
                                          {"version", no_argument, nullptr, 'v'},
                                          {nullptr, 0, nullptr, 0}};

    Options options;
    if (access(ANTIMICROX_MAPPINGS, R_OK) == 0)
        options.mappings = ANTIMICROX_MAPPINGS;
    std::string quitProgram;
    std::string checkedFile;
    std::string globalConfig;
    bool bundledSdl = false;
    bool dryRun = false;
    bool list = false;

    int option = 0;
    while ((option = getopt_long(argc, argv, "p:c:s:m:q:xgnlhv", LONG_OPTIONS, nullptr)) != -1)
    {
        switch (option)
        {
        case 'p':
            options.assignments.push_back({optarg, ""});
            break;
        case 'c':
            if (options.assignments.empty())
                throw std::invalid_argument("--profile-controller has to follow a --profile or --xbox");
            options.assignments.back().controller = optarg;
            break;
        case 'x':
            options.assignments.push_back({XBOX_PROFILE, ""});
            break;
        case 's':
            options.startSet = parseNumber(optarg, "startSet", 1, NUMBER_OF_SETS) - 1;
            break;
        case 'm':
            options.mappings = optarg;
            break;
        case 'g':
            options.grab = true;
            break;
        case 'q':
            quitProgram = optarg;
            if (quitProgram.empty() || quitProgram.find('/') != std::string::npos)
                throw std::invalid_argument("--quit-program needs the name of a program without path");
            break;
        case QuitHotkey:
            options.quitHotkey = parseHotkey(optarg);
            break;
        case BundledSdl:
            if (!sdl::isBundled())
                throw std::invalid_argument("--bundled-sdl is not available, this program was built without own SDL");
            bundledSdl = true;
            break;
        case Screen: {
            char rest = '\0';
            if (std::sscanf(optarg, "%dx%d%c", &options.screenWidth, &options.screenHeight, &rest) != 2 ||
                options.screenWidth <= 0 || options.screenHeight <= 0)
                throw std::invalid_argument("--screen needs a size like 1920x1080");
            break;
        }
        case PollRate:
            options.pollRate = parseNumber(optarg, "poll-rate", 1, 100);
            break;
        case MouseRate:
            options.mouseRate = parseNumber(optarg, "mouse-rate", 1, 100);
            break;
        case 'n':
            dryRun = true;
            break;
        case 'l':
            list = true;
            break;
        case Check:
            checkedFile = optarg;
            break;
        case Game:
            options.gptk.game = optarg;
            break;
        case TextInput:
            options.gptk.textInput = true;
            break;
        case TextPreset:
            options.gptk.textPreset = optarg;
            break;
        case GlobalConfig:
            globalConfig = optarg;
            break;
        case Level:
            setLogLevel(parseLogLevel(optarg));
            break;
        case 'h':
            printHelp();
            return EXIT_SUCCESS;
        case 'v':
            std::puts("antimicroxd " ANTIMICROX_VERSION);
            return EXIT_SUCCESS;
        default:
            return EXIT_FAILURE; // getopt has already printed the reason
        }
    }

    if (options.gptk.game.empty())
        options.gptk.game = gptkGameName(quitProgram);
    options.gptk.globalFile = findGlobalConfig(globalConfig);
    readTextVariables(options.gptk);
    if (!checkedFile.empty())
        return checkProfile(checkedFile, options.gptk);

    std::string error;
    if (sdl::isBundled() && !bundledSdl && !sdl::useSystemSdl(error))
        logMessage(LogLevel::Warning, "Using the bundled SDL, the one of the system can not be used: " + error);
    logMessage(LogLevel::Debug, "SDL " + sdl::version());

    if (list)
        return listControllers(options.mappings);
    for (int i = optind; i < argc; i++)
        options.assignments.push_back({argv[i], ""});
    if (options.assignments.empty())
        throw std::invalid_argument("No profile specified, see --help");

    const auto unassigned = [&](bool xbox) {
        return std::any_of(options.assignments.begin(), options.assignments.end(), [&](const Assignment &assignment) {
            return assignment.controller.empty() && (assignment.profile == XBOX_PROFILE) == xbox;
        });
    };
    if (unassigned(true) && unassigned(false))
        throw std::invalid_argument("--xbox replaces the profile. Assign both to different controllers with -c or use "
                                    "\"overlay = xbox\" in a gptokeyb file to combine them");

    if (!quitProgram.empty() && options.quitHotkey.empty())
        options.quitHotkey = parseHotkey("back+start");

    // The controller is available again and all keys are released before the program gets closed
    const bool hotkeyPressed = run(options, dryRun);
    if (!hotkeyPressed || quitProgram.empty())
        return EXIT_SUCCESS;
    if (dryRun)
    {
        std::printf("close %s\n", quitProgram.c_str());
        return EXIT_SUCCESS;
    }
    return closeProgram(quitProgram, CLOSE_TIMEOUT) ? EXIT_SUCCESS : EXIT_FAILURE;
}

} // namespace

int main(int argc, char **argv)
{
    try
    {
        return parseAndRun(argc, argv);
    } catch (const std::exception &error)
    {
        logMessage(LogLevel::Error, error.what());
        return EXIT_FAILURE;
    }
}
