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

#include <map>
#include <string>
#include <vector>

namespace amx {

const int NUMBER_OF_SETS = 8;
const int AXIS_MIN = -32767;
const int AXIS_MAX = 32767;

/** @brief Single action assigned to a button. */
struct Slot
{
    enum class Mode
    {
        Keyboard,
        MouseButton,
        MouseMovement,
        Pause,
        Hold,
        Cycle,
        Distance,
        Release,
        MouseSpeedMod,
        KeyPress,
        Delay,
        LoadProfile,
        SetChange,
        TextEntry,
        Execute,
        Mix
    };

    Mode mode = Mode::Keyboard;
    /** evdev code, mouse button, direction, time or percentage; depends on mode */
    int code = 0;
    std::string text;
    std::string arguments;
    std::vector<Slot> mix;
};

enum class MouseCurve
{
    Precision,
    Linear,
    Quadratic,
    Cubic,
    QuadraticExtreme,
    Power,
    EasingQuadratic,
    EasingCubic
};

enum class AccelCurve
{
    Linear,
    EaseOutSine,
    EaseOutQuad,
    EaseOutCubic
};

enum class TurboMode
{
    Normal,
    Gradient,
    Pulse
};

enum class SetCondition
{
    Disabled,
    OneWay,
    TwoWay,
    WhileHeld
};

struct ButtonConfig
{
    std::vector<Slot> slots;

    bool toggle = false;
    bool turbo = false;
    int turboInterval = 0;
    TurboMode turboMode = TurboMode::Normal;

    bool cycleReset = false;
    int cycleResetInterval = 0;

    int setSelection = -1;
    SetCondition setCondition = SetCondition::Disabled;

    int mouseSpeedX = 50;
    int mouseSpeedY = 50;
    int wheelSpeedX = 20;
    int wheelSpeedY = 20;
    MouseCurve mouseCurve = MouseCurve::Precision;
    double sensitivity = 1.0;
    double easingDuration = 0.5;

    bool spring = false;
    bool springRelative = false;
    int springWidth = 0;
    int springHeight = 0;
    int springReleaseRadius = 0;

    bool extraAcceleration = false;
    double accelMultiplier = 2.0;
    double accelStart = 0.0;
    double accelMinThreshold = 10.0;
    double accelMaxThreshold = 100.0;
    double accelDuration = 0.1;
    AccelCurve accelCurve = AccelCurve::Linear;
};

enum class Throttle
{
    NegativeHalf = -2,
    Negative = -1,
    Normal = 0,
    Positive = 1,
    PositiveHalf = 2
};

struct AxisConfig
{
    int deadZone = 6000;
    int maxZone = 32000;
    Throttle throttle = Throttle::Normal;
    /** False if the profile did not specify a throttle, it can be detected then */
    bool throttleSet = false;
    ButtonConfig negative;
    ButtonConfig positive;
};

enum class DirectionMode
{
    Standard,
    EightWay,
    FourWayCardinal,
    FourWayDiagonal
};

struct StickConfig
{
    int deadZone = 8000;
    int maxZone = 32000;
    int modifierZone = 8000;
    bool modifierZoneInverted = false;
    int diagonalRange = 45;
    double squareStick = 0.0;
    int delay = 0;
    DirectionMode mode = DirectionMode::Standard;
    /** Index 1-8, clockwise starting with up. */
    std::map<int, ButtonConfig> buttons;
    ButtonConfig modifier;
};

struct DPadConfig
{
    DirectionMode mode = DirectionMode::Standard;
    int delay = 0;
    /** Index is a bitmask: up 1, right 2, down 4, left 8. */
    std::map<int, ButtonConfig> buttons;
};

/** @brief Configuration of one set, all indexes start with zero. */
struct SetConfig
{
    std::map<int, ButtonConfig> buttons;
    std::map<int, AxisConfig> axes;
    std::map<int, StickConfig> sticks;
    std::map<int, DPadConfig> dpads;
    std::map<int, DPadConfig> vdpads;
};

struct StickAxes
{
    int x;
    int y;
};

/** @brief Connects a button or one half of an axis to a virtual D-pad. */
struct VDPadInput
{
    int direction = 0;
    /** Joystick button or -1 if an axis is used */
    int button = -1;
    int axis = -1;
    bool positive = false;
};

struct StickCalibration
{
    /** Unique ID of the calibrated device, empty for any device */
    std::string device;
    int stick;
    double offsetX;
    double gainX;
    double offsetY;
    double gainY;
};

struct Profile
{
    std::string path;
    /** True for "gamecontroller" profiles, false for "joystick" profiles */
    bool gameController = true;
    int keyPressTime = 100;
    SetConfig sets[NUMBER_OF_SETS];
    std::map<int, StickAxes> sticks;
    std::map<int, std::vector<VDPadInput>> vdpads;
    std::vector<StickCalibration> calibrations;
    /** Content that was understood, but cannot be used by the daemon. */
    std::vector<std::string> warnings;
};

/**
 * @brief Reads an AntiMicroX profile (.amgp or .xml).
 * @throws std::runtime_error if the file is not a usable profile
 */
Profile loadProfile(const std::string &path);

} // namespace amx
