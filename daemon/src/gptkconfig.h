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

#include <array>
#include <map>
#include <string>
#include <vector>

namespace amx {

/** @brief Inputs in the order used by gptokeyb2, directions are always up, down, left, right. */
enum GptkInput
{
    GptkA,
    GptkB,
    GptkX,
    GptkY,
    GptkL1,
    GptkL2,
    GptkL3,
    GptkR1,
    GptkR2,
    GptkR3,
    GptkStart,
    GptkBack,
    GptkGuide,
    GptkDPad,
    GptkLeftStick = GptkDPad + 4,
    GptkRightStick = GptkLeftStick + 4,
    GptkInputCount = GptkRightStick + 4
};

enum GptkModifier
{
    GptkShift = 1,
    GptkCtrl = 2,
    GptkAlt = 4
};

struct GptkState;

/** @brief Everything that happens if an input is used. */
struct GptkBinding
{
    enum class Action
    {
        None,
        /** Use the binding of the state below */
        Parent,
        MouseSlow,
        PopState,
        HoldState,
        PushState,
        SetState,
        /** Works in all layouts */
        TypeText,
        AddLetter,
        RemoveLetter,
        NextLetter,
        PreviousLetter,
        JumpForward,
        JumpBack,
        NextWord,
        PreviousWord,
        UpperCase,
        LowerCase,
        ToggleCase,
        FinishText,
        CancelText
    };

    enum class Target
    {
        None,
        Key,
        MouseButton,
        Wheel,
        /** Same input of the virtual Xbox controller */
        Pad
    };

    Action action = Action::None;
    Target target = Target::None;
    /** evdev code, mouse button, direction of the wheel or GptkInput */
    int code = 0;
    int modifiers = 0;
    bool repeat = false;
    /** Send the key after the release and only if the input was not used as hotkey */
    bool afterRelease = false;
    std::string stateName;
    /** Only for TypeText */
    std::string text;
    const GptkState *state = nullptr;
};

/** @brief Use of a stick or the D-pad as a whole instead of four directions. */
enum class GptkMotion
{
    Parent,
    Off,
    /** Moves the mouse */
    Relative,
    Absolute,
    /** Moves a stick of the virtual Xbox controller */
    LeftPadStick,
    RightPadStick
};

/** @brief A layout, called "controls" in the files. */
struct GptkState
{
    std::array<GptkBinding, GptkInputCount> inputs;
    /** D-pad, left stick, right stick */
    std::array<GptkMotion, 3> motion = {GptkMotion::Off, GptkMotion::Off, GptkMotion::Off};
    /** Zero to use the value of the state below */
    int wheelAmount = 0;
    /** Names of the selected sets for text input */
    std::string characters;
    std::string words;
    /** Start with a capital letter after a space and with a small one otherwise */
    bool autoCapitals = false;
};

enum class GptkDeadZone
{
    /** Method of the first gptokeyb, uses mouseDivisor */
    Classic,
    Axial,
    Radial,
    ScaledRadial,
    SlopedAxial,
    SlopedScaledAxial,
    Hybrid
};

struct GptkConfig
{
    std::string path;
    /** True for files of the first gptokeyb, false for gptokeyb2 */
    bool classic = false;
    /** True if a virtual Xbox controller is needed */
    bool usesPad = false;

    int repeatDelay = 500;
    int repeatInterval = 60;

    GptkDeadZone deadZoneMode = GptkDeadZone::Axial;
    /** Used if a stick moves the mouse */
    int mouseDeadZoneX = 1000;
    int mouseDeadZoneY = 1000;
    /** Used if a stick presses keys */
    int keyDeadZoneX = 1000;
    int keyDeadZoneY = 1000;
    int triggerDeadZone = 3000;

    /** Pixels per step at the end of the stick */
    int mouseScale = 512;
    int mouseDivisor = 512;
    int mouseDelay = 16;
    int mouseSlowScale = 50;
    int dpadMouseStep = 5;
    bool dpadMouseNormalize = true;

    /** Absolute mode, in a virtual screen with a size of 1280x1024 */
    int absoluteCenterX = 640;
    int absoluteCenterY = 512;
    int absoluteStep = 350;
    int absoluteDeadZone = 3;
    int absoluteRotation = 0;

    /** Name is lower case without "controls:", the main state is called "controls" */
    std::map<std::string, GptkState> states;
    const GptkState *initial = nullptr;

    std::map<std::string, std::string> characterSets;
    std::map<std::string, std::vector<std::string>> wordSets;

    /** Content that cannot be used */
    std::vector<std::string> warnings;

    // The states contain pointers to each other
    GptkConfig() = default;
    GptkConfig(GptkConfig &&) = default;
    GptkConfig(const GptkConfig &) = delete;
    GptkConfig &operator=(const GptkConfig &) = delete;
};

/** @brief Settings which do not belong to a single file. */
struct GptkEnvironment
{
    /** Read after files of gptokeyb2 and overrides them, can be empty */
    std::string globalFile;
    /** Sections like [config:NAME] are only used for this game */
    std::string game;

    /** Start + Down opens the text input */
    bool textInput = false;
    /** Start + Left types this text, Start + Right presses enter */
    std::string textPreset;
    bool textCapitals = true;
    /** Name of the characters for the text input */
    std::string textCharacters = "extended";
};

/** @returns name of the program without suffixes like ".x86_64", same as in gptokeyb2 */
std::string gptkGameName(const std::string &program);

/** Can be used instead of a path, passes everything to a virtual Xbox controller */
const char XBOX_PROFILE[] = "virtual Xbox controller";

/** @returns true if the file exists and is not an XML profile */
bool isGptkFile(const std::string &path);

/**
 * @brief Reads a configuration file of gptokeyb or gptokeyb2.
 *
 * Both use different defaults and units. Files with sections or other features
 * of gptokeyb2 are read as such, everything else like the first gptokeyb.
 * The HOTKEY environment variable selects the hotkey, same as for these programs.
 * @throws std::runtime_error if the file is not usable
 */
GptkConfig loadGptkConfig(const std::string &path, const GptkEnvironment &environment = {});

} // namespace amx
