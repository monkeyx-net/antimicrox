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

#include "profile.h"
#include "keymap.h"

#include <algorithm>
#include <cctype>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <pugixml.hpp>
#include <set>
#include <stdexcept>

namespace fs = std::filesystem;

namespace amx {

namespace {

/** Indexes used by SDL_GameController, the parser itself does not depend on SDL. */
const int TRIGGER_LEFT = 4;
const int TRIGGER_RIGHT = 5;
const int BUTTON_DPAD_UP = 11;

/** First profile version that does not store native X11 key codes. */
const int FIRST_PORTABLE_VERSION = 6;

int toInt(const char *text, int fallback = 0)
{
    char *end = nullptr;
    const long value = std::strtol(text, &end, 0); // also accepts hexadecimal values
    return end == text ? fallback : static_cast<int>(value);
}

int childInt(const pugi::xml_node &node, const char *name, int fallback) { return toInt(node.child_value(name), fallback); }

/** Reads a value and ignores it if it is outside of the allowed range, like the Qt application does. */
template <typename T> void readBounded(const pugi::xml_node &node, const char *name, T min, T max, T &target)
{
    const pugi::xml_node child = node.child(name);
    if (!child)
        return;
    const double value = child.text().as_double(static_cast<double>(min) - 1);
    if (value >= min && value <= max)
        target = static_cast<T>(value);
}

bool isTrue(const pugi::xml_node &node, const char *name) { return std::strcmp(node.child_value(name), "true") == 0; }

template <typename T> T lookup(const std::map<std::string, T> &values, const std::string &key, T fallback)
{
    const auto it = values.find(key);
    return it == values.end() ? fallback : it->second;
}

class Parser
{
  public:
    explicit Parser(const std::string &path)
    {
        m_profile.path = fs::absolute(path).string();
        pugi::xml_document document;
        const pugi::xml_parse_result result = document.load_file(path.c_str());
        if (!result)
            throw std::runtime_error(path + ": " + result.description());

        const pugi::xml_node root = document.document_element();
        const std::string rootName = root.name();
        if (rootName != "gamecontroller" && rootName != "joystick")
            throw std::runtime_error(path + ": not an AntiMicroX profile (root node is not a joystick or controller)");

        m_profile.gameController = (rootName == "gamecontroller");
        const int version = root.attribute("configversion").as_int();
        if (!m_profile.gameController && version >= 2 && version < FIRST_PORTABLE_VERSION)
            throw std::runtime_error(path + ": profile version " + std::to_string(version) +
                                     " is too old, open it with the AntiMicroX GUI once to convert it");

        readDevice(root);
        linkSetChanges();
    }

    Profile &&take() { return std::move(m_profile); }

  private:
    void warn(const std::string &message)
    {
        if (m_reported.insert(message).second)
            m_profile.warnings.push_back(message);
    }

    void readDevice(const pugi::xml_node &root)
    {
        const int keyPressTime = childInt(root, "keyPressTime", 0);
        if (keyPressTime >= 10)
            m_profile.keyPressTime = keyPressTime;

        if (m_profile.gameController)
        {
            m_profile.sticks = {{0, {0, 1}}, {1, {2, 3}}};
            std::vector<VDPadInput> dpad(4);
            const int directions[] = {1, 4, 8, 2}; // SDL order: up, down, left, right
            for (int i = 0; i < 4; i++)
            {
                dpad[i].direction = directions[i];
                dpad[i].button = BUTTON_DPAD_UP + i;
            }
            m_profile.vdpads[0] = dpad;
        } else
        {
            readAssociations(root);
        }

        for (const pugi::xml_node &node : root.child("sets").children("set"))
        {
            const int index = node.attribute("index").as_int() - 1;
            if (index >= 0 && index < NUMBER_OF_SETS)
                readSet(node, m_profile.sets[index]);
        }

        for (const pugi::xml_node &node : root.children("calibration"))
        {
            for (const pugi::xml_node &stick : node.children("stick"))
                m_profile.calibrations.push_back(
                    {node.attribute("device").as_string(), stick.attribute("index").as_int(),
                     stick.attribute("offsetx").as_double(), stick.attribute("gainx").as_double(),
                     stick.attribute("offsety").as_double(), stick.attribute("gainy").as_double()});
        }
    }

    void readAssociations(const pugi::xml_node &root)
    {
        for (const pugi::xml_node &node : root.children("stickAxisAssociation"))
        {
            const int index = node.attribute("index").as_int();
            const int x = node.attribute("xAxis").as_int();
            const int y = node.attribute("yAxis").as_int();
            if (index > 0 && x > 0 && y > 0)
                m_profile.sticks[index - 1] = {x - 1, y - 1};
        }

        for (const pugi::xml_node &node : root.children("vdpadButtonAssociations"))
        {
            const int index = node.attribute("index").as_int();
            if (index <= 0)
                continue;
            for (const pugi::xml_node &association : node.children("vdpadButtonAssociation"))
            {
                VDPadInput input;
                input.direction = association.attribute("direction").as_int();
                const int axis = association.attribute("axis").as_int();
                const int button = association.attribute("button").as_int();
                if (input.direction <= 0)
                    continue;
                if (axis > 0 && (button == 0 || button == 1))
                {
                    input.axis = axis - 1;
                    input.positive = (button == 1);
                } else if (axis <= 0 && button > 0)
                {
                    input.button = button - 1;
                } else
                {
                    continue;
                }
                m_profile.vdpads[index - 1].push_back(input);
            }
        }
    }

    void readSet(const pugi::xml_node &node, SetConfig &set)
    {
        for (const pugi::xml_node &child : node.children())
        {
            const std::string name = child.name();
            int index = child.attribute("index").as_int() - 1;

            if (name == "sensor")
            {
                if (child.find_node([](const pugi::xml_node &n) { return std::strcmp(n.name(), "slot") == 0; }))
                    warn("gyroscope and accelerometer mappings are not supported and will be ignored");
                continue;
            }
            if (index < 0)
                continue;

            if (name == "button")
                set.buttons[index] = readButton(child);
            else if (name == "axis" && !m_profile.gameController)
                set.axes[index] = readAxis(child, "axisbutton", AxisConfig());
            else if (name == "trigger" && m_profile.gameController)
            {
                if (index < 2) // older profiles
                    index += TRIGGER_LEFT;
                if (index == TRIGGER_LEFT || index == TRIGGER_RIGHT)
                    set.axes[index] = readAxis(child, "triggerbutton", defaultTrigger());
            } else if (name == "stick")
                set.sticks[index] = readStick(child);
            else if (name == "dpad" && !m_profile.gameController)
                set.dpads[index] = readDPad(child);
            else if (name == "vdpad" || name == "dpad")
                set.vdpads[index] = readDPad(child);
        }

        if (m_profile.gameController)
        {
            set.axes.emplace(TRIGGER_LEFT, defaultTrigger());
            set.axes.emplace(TRIGGER_RIGHT, defaultTrigger());
        }
    }

    static AxisConfig defaultTrigger()
    {
        AxisConfig trigger;
        trigger.deadZone = 2000;
        trigger.throttle = Throttle::PositiveHalf;
        trigger.throttleSet = true;
        return trigger;
    }

    AxisConfig readAxis(const pugi::xml_node &node, const char *buttonName, AxisConfig axis)
    {
        static const std::map<std::string, Throttle> THROTTLES = {{"negativehalf", Throttle::NegativeHalf},
                                                                  {"negative", Throttle::Negative},
                                                                  {"normal", Throttle::Normal},
                                                                  {"positive", Throttle::Positive},
                                                                  {"positivehalf", Throttle::PositiveHalf}};
        axis.deadZone = std::abs(childInt(node, "deadZone", axis.deadZone));
        axis.maxZone = std::min(std::abs(childInt(node, "maxZone", axis.maxZone)), AXIS_MAX);
        axis.throttle = lookup(THROTTLES, node.child_value("throttle"), axis.throttle);
        axis.throttleSet = static_cast<bool>(node.child("throttle"));

        for (const pugi::xml_node &button : node.children(buttonName))
        {
            const int index = button.attribute("index").as_int();
            if (index == 1)
                axis.negative = readButton(button);
            else if (index == 2)
                axis.positive = readButton(button);
        }
        return axis;
    }

    static DirectionMode readMode(const pugi::xml_node &node)
    {
        static const std::map<std::string, DirectionMode> MODES = {{"eight-way", DirectionMode::EightWay},
                                                                   {"four-way", DirectionMode::FourWayCardinal},
                                                                   {"diagonal", DirectionMode::FourWayDiagonal}};
        return lookup(MODES, node.child_value("mode"), DirectionMode::Standard);
    }

    StickConfig readStick(const pugi::xml_node &node)
    {
        StickConfig stick;
        stick.deadZone = std::min(std::abs(childInt(node, "deadZone", stick.deadZone)), AXIS_MAX);
        stick.maxZone = std::min(std::abs(childInt(node, "maxZone", stick.maxZone)), AXIS_MAX);
        if (stick.maxZone <= stick.deadZone)
        {
            warn("a stick with a dead zone larger than its maximum zone uses default zones");
            stick.deadZone = StickConfig().deadZone;
            stick.maxZone = StickConfig().maxZone;
        }
        const int modifierZone = std::abs(childInt(node, "modifierZone", stick.modifierZone));
        if (modifierZone > stick.deadZone && modifierZone < stick.maxZone)
            stick.modifierZone = modifierZone;
        stick.modifierZoneInverted = childInt(node, "modifierZoneInverted", 0) != 0;
        readBounded(node, "diagonalRange", 1, 90, stick.diagonalRange);
        int square = 0;
        readBounded(node, "squareStick", 1, 100, square);
        stick.squareStick = square / 100.0;
        readBounded(node, "stickDelay", 0, 1000, stick.delay);
        stick.mode = readMode(node);

        for (const pugi::xml_node &button : node.children("stickbutton"))
            stick.buttons[button.attribute("index").as_int()] = readButton(button);
        if (const pugi::xml_node modifier = node.child("stickmodifierbutton"))
        {
            stick.modifier = readButton(modifier);
            stick.modifier.setCondition = SetCondition::Disabled;
        }
        return stick;
    }

    DPadConfig readDPad(const pugi::xml_node &node)
    {
        DPadConfig dpad;
        dpad.mode = readMode(node);
        readBounded(node, "dpadDelay", 0, 1000, dpad.delay);
        for (const pugi::xml_node &button : node.children("dpadbutton"))
            dpad.buttons[button.attribute("index").as_int()] = readButton(button);
        return dpad;
    }

    ButtonConfig readButton(const pugi::xml_node &node)
    {
        static const std::map<std::string, TurboMode> TURBO_MODES = {{"gradient", TurboMode::Gradient},
                                                                     {"pulse", TurboMode::Pulse}};
        static const std::map<std::string, SetCondition> CONDITIONS = {
            {"one-way", SetCondition::OneWay}, {"two-way", SetCondition::TwoWay}, {"while-held", SetCondition::WhileHeld}};
        static const std::map<std::string, MouseCurve> CURVES = {{"linear", MouseCurve::Linear},
                                                                 {"quadratic", MouseCurve::Quadratic},
                                                                 {"cubic", MouseCurve::Cubic},
                                                                 {"quadratic-extreme", MouseCurve::QuadraticExtreme},
                                                                 {"power", MouseCurve::Power},
                                                                 {"precision", MouseCurve::Precision},
                                                                 {"easing-quadratic", MouseCurve::EasingQuadratic},
                                                                 {"easing-cubic", MouseCurve::EasingCubic}};
        static const std::map<std::string, AccelCurve> ACCEL_CURVES = {{"easeoutsine", AccelCurve::EaseOutSine},
                                                                       {"easeoutquad", AccelCurve::EaseOutQuad},
                                                                       {"easeoutcubic", AccelCurve::EaseOutCubic}};

        ButtonConfig button;
        for (const pugi::xml_node &slotNode : node.child("slots").children("slot"))
        {
            Slot slot;
            if (readSlot(slotNode, slot))
                button.slots.push_back(std::move(slot));
        }

        button.toggle = isTrue(node, "toggle");
        button.turbo = isTrue(node, "useturbo") && allowsTurbo(button.slots);
        button.turboInterval = childInt(node, "turbointerval", 0);
        if (button.turboInterval < 10)
            button.turboInterval = 100;
        button.turboMode = lookup(TURBO_MODES, node.child_value("turbomode"), TurboMode::Normal);

        button.cycleReset = isTrue(node, "cycleresetactive");
        readBounded(node, "cycleresetinterval", 10, 60000, button.cycleResetInterval);

        int selection = 0;
        readBounded(node, "setselect", 0, NUMBER_OF_SETS, selection);
        button.setSelection = selection - 1;
        if (button.setSelection >= 0)
            button.setCondition = lookup(CONDITIONS, node.child_value("setselectcondition"), SetCondition::Disabled);

        readBounded(node, "mousespeedx", 1, 300, button.mouseSpeedX);
        readBounded(node, "mousespeedy", 1, 300, button.mouseSpeedY);
        readBounded(node, "wheelspeedx", 1, 100, button.wheelSpeedX);
        readBounded(node, "wheelspeedy", 1, 100, button.wheelSpeedY);
        button.mouseCurve = lookup(CURVES, node.child_value("mouseacceleration"), MouseCurve::Precision);
        readBounded(node, "mousesensitivity", 0.001, 1000.0, button.sensitivity);
        readBounded(node, "easingduration", 0.2, 5.0, button.easingDuration);

        button.spring = std::strcmp(node.child_value("mousemode"), "spring") == 0;
        button.springRelative = isTrue(node, "relativespring");
        readBounded(node, "mousespringwidth", 0, 65535, button.springWidth);
        readBounded(node, "mousespringheight", 0, 65535, button.springHeight);
        if (!button.springRelative)
            readBounded(node, "springreleaseradius", 0, 100, button.springReleaseRadius);

        button.extraAcceleration = isTrue(node, "extraacceleration");
        readBounded(node, "accelerationmultiplier", 1.0, 200.0, button.accelMultiplier);
        readBounded(node, "startaccelmultiplier", 0.0, 100.0, button.accelStart);
        readBounded(node, "maxaccelthreshold", 1.0, 100.0, button.accelMaxThreshold);
        readBounded(node, "minaccelthreshold", 1.0, 100.0, button.accelMinThreshold);
        button.accelMinThreshold = std::min(button.accelMinThreshold, button.accelMaxThreshold);
        readBounded(node, "accelextraduration", 0.0, 5.0, button.accelDuration);
        button.accelCurve = lookup(ACCEL_CURVES, node.child_value("extraaccelerationcurve"), AccelCurve::Linear);
        return button;
    }

    static bool allowsTurbo(const std::vector<Slot> &slots)
    {
        return std::none_of(slots.begin(), slots.end(), [](const Slot &slot) {
            switch (slot.mode)
            {
            case Slot::Mode::Pause:
            case Slot::Mode::Hold:
            case Slot::Mode::Distance:
            case Slot::Mode::Release:
            case Slot::Mode::LoadProfile:
            case Slot::Mode::SetChange:
                return true;
            default:
                return false;
            }
        });
    }

    /** @returns false if the slot has to be skipped */
    bool readSlot(const pugi::xml_node &node, Slot &slot)
    {
        static const std::map<std::string, Slot::Mode> MODES = {{"keyboard", Slot::Mode::Keyboard},
                                                                {"mousebutton", Slot::Mode::MouseButton},
                                                                {"mousemovement", Slot::Mode::MouseMovement},
                                                                {"pause", Slot::Mode::Pause},
                                                                {"hold", Slot::Mode::Hold},
                                                                {"cycle", Slot::Mode::Cycle},
                                                                {"distance", Slot::Mode::Distance},
                                                                {"release", Slot::Mode::Release},
                                                                {"mousespeedmod", Slot::Mode::MouseSpeedMod},
                                                                {"keypress", Slot::Mode::KeyPress},
                                                                {"delay", Slot::Mode::Delay},
                                                                {"loadprofile", Slot::Mode::LoadProfile},
                                                                {"setchange", Slot::Mode::SetChange},
                                                                {"textentry", Slot::Mode::TextEntry},
                                                                {"execute", Slot::Mode::Execute},
                                                                {"mix", Slot::Mode::Mix}};

        const std::string modeName = node.child_value("mode");
        const auto mode = MODES.find(modeName);
        if (mode == MODES.end())
        {
            warn("slot with unknown mode \"" + modeName + "\" ignored");
            return false;
        }
        slot.mode = mode->second;
        slot.code = childInt(node, "code", 0);

        switch (slot.mode)
        {
        case Slot::Mode::Keyboard: {
            const int key = profileKeyToEvdev(slot.code);
            if (key == 0)
            {
                warn("key " + std::string(node.child_value("code")) + " is not available with uinput and will be ignored");
                return false;
            }
            slot.code = key;
            return true;
        }
        case Slot::Mode::MouseButton:
            if (slot.code < 1 || slot.code > 9)
            {
                warn("unknown mouse button " + std::to_string(slot.code) + " ignored");
                return false;
            }
            return true;
        case Slot::Mode::MouseMovement:
            return slot.code >= 1 && slot.code <= 4;
        case Slot::Mode::SetChange:
            return slot.code >= 0 && slot.code < NUMBER_OF_SETS;
        case Slot::Mode::LoadProfile: {
            fs::path target = node.child_value("profile");
            if (target.empty())
                return false;
            if (target.is_relative())
                target = fs::path(m_profile.path).parent_path() / target;
            slot.text = target.string();
            std::error_code error;
            if (!fs::exists(target, error))
            {
                warn("profile " + slot.text + " does not exist, action ignored");
                return false;
            }
            return true;
        }
        case Slot::Mode::TextEntry:
            slot.text = node.child_value("text");
            return !slot.text.empty();
        case Slot::Mode::Execute: {
            slot.text = node.child_value("path");
            slot.arguments = node.child_value("arguments");
            std::error_code error;
            if (slot.text.empty() || !fs::exists(slot.text, error))
            {
                warn("program " + slot.text + " does not exist, action ignored");
                return false;
            }
            return true;
        }
        case Slot::Mode::Mix:
            for (const pugi::xml_node &child : node.child("slots").children("slot"))
            {
                Slot part;
                if (!readSlot(child, part))
                    continue;
                if (part.mode == Slot::Mode::Keyboard)
                    slot.mix.push_back(std::move(part));
                else
                    warn("only keyboard keys can be part of a combined action, others are ignored");
            }
            return !slot.mix.empty();
        default:
            return slot.code >= 0;
        }
    }

    /**
     * Two-way and while-held set changes also have to be known by the same
     * button of the target set to be able to return. The profile usually
     * contains both, but that is not guaranteed.
     */
    void linkSetChanges()
    {
        for (int i = 0; i < NUMBER_OF_SETS; i++)
        {
            for (auto &item : m_profile.sets[i].buttons)
                link(item.second, i, [&](SetConfig &s) -> ButtonConfig & { return s.buttons[item.first]; });
            for (auto &item : m_profile.sets[i].axes)
            {
                const AxisConfig fallback = m_profile.gameController ? defaultTrigger() : AxisConfig();
                auto axis = [&](SetConfig &s) -> AxisConfig & { return s.axes.emplace(item.first, fallback).first->second; };
                link(item.second.negative, i, [&](SetConfig &s) -> ButtonConfig & { return axis(s).negative; });
                link(item.second.positive, i, [&](SetConfig &s) -> ButtonConfig & { return axis(s).positive; });
            }
            for (auto &item : m_profile.sets[i].sticks)
                for (auto &button : item.second.buttons)
                    link(button.second, i,
                         [&](SetConfig &s) -> ButtonConfig & { return s.sticks[item.first].buttons[button.first]; });
            for (auto &item : m_profile.sets[i].dpads)
                for (auto &button : item.second.buttons)
                    link(button.second, i,
                         [&](SetConfig &s) -> ButtonConfig & { return s.dpads[item.first].buttons[button.first]; });
            for (auto &item : m_profile.sets[i].vdpads)
                for (auto &button : item.second.buttons)
                    link(button.second, i,
                         [&](SetConfig &s) -> ButtonConfig & { return s.vdpads[item.first].buttons[button.first]; });
        }
    }

    template <typename F> void link(const ButtonConfig &source, int originSet, F getButton)
    {
        const SetCondition condition = source.setCondition;
        const int target = source.setSelection;
        if ((condition != SetCondition::TwoWay && condition != SetCondition::WhileHeld) || target == originSet)
            return;
        ButtonConfig &button = getButton(m_profile.sets[target]);
        if (button.setCondition == SetCondition::Disabled)
        {
            button.setCondition = condition;
            button.setSelection = originSet;
        }
    }

    Profile m_profile;
    std::set<std::string> m_reported;
};

} // namespace

Profile loadProfile(const std::string &path) { return Parser(path).take(); }

} // namespace amx
