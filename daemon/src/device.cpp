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

#include "device.h"
#include "log.h"

#include <algorithm>
#include <cmath>
#include <cstdlib>

namespace amx {

namespace {

const double DEGREES = 57.29577951308232;

/** Resting position of a trigger that is reported as full axis */
const int TRIGGER_REST = -30000;

enum StickDirection
{
    StickUp = 1,
    StickRight = 3,
    StickDown = 5,
    StickLeft = 7
};

enum DPadDirection
{
    DPadUp = 1,
    DPadRight = 2,
    DPadDown = 4,
    DPadLeft = 8
};

bool isDiagonal(int stickDirection) { return stickDirection != 0 && stickDirection % 2 == 0; }

/** @returns ratio of the usable range, guards against a dead zone that covers everything */
double ratio(double value, double range) { return range > 0.0 ? std::clamp(value / range, 0.0, 1.0) : 0.0; }

/** @returns 0.0 for positions on the opposite side of the button's direction */
double sideDistance(double value, double maximum, bool positive)
{
    if (maximum <= 0.0 || (value > 0) != positive)
        return 0.0;
    return std::clamp(value / maximum, -1.0, 1.0);
}

} // namespace

// ---------------------------------------------------------------- DPad

DPad::DPad(Context &context, const DPadConfig &config, ButtonMap buttons)
    : m_context(context)
    , m_config(config)
    , m_buttons(std::move(buttons))
{
}

void DPad::update(int direction, bool ignoreSets)
{
    if (direction == m_direction)
        return;
    m_direction = direction;

    if (ignoreSets || m_config.delay == 0)
        apply(ignoreSets);
    else if (m_direction == m_appliedDirection)
        m_delayEnd = NEVER;
    else if (m_delayEnd == NEVER)
        m_delayEnd = m_context.now + m_config.delay;
}

void DPad::updateDirection(int bit, bool pressed, bool ignoreSets)
{
    update(pressed ? (m_direction | bit) : (m_direction & ~bit), ignoreSets);
}

void DPad::poll()
{
    if (m_context.now >= m_delayEnd)
        apply(false);
}

void DPad::reset()
{
    m_direction = m_appliedDirection = m_active = 0;
    m_delayEnd = NEVER;
}

int DPad::activeButtons() const
{
    const bool diagonal = (m_direction & (m_direction - 1)) != 0;
    switch (m_config.mode)
    {
    case DirectionMode::Standard: {
        int result = 0;
        for (const int bit : {DPadUp, DPadRight, DPadDown, DPadLeft})
            result |= (m_direction & bit) ? (1 << bit) : 0;
        return result;
    }
    case DirectionMode::EightWay:
        return m_direction ? 1 << m_direction : 0;
    case DirectionMode::FourWayDiagonal:
        return diagonal ? 1 << m_direction : 0;
    case DirectionMode::FourWayCardinal:
        break;
    }

    switch (m_direction)
    {
    case DPadUp | DPadRight:
        return 1 << DPadUp;
    case DPadDown | DPadRight:
        return 1 << DPadRight;
    case DPadDown | DPadLeft:
        return 1 << DPadDown;
    case DPadUp | DPadLeft:
        return 1 << DPadLeft;
    default:
        return m_direction ? 1 << m_direction : 0;
    }
}

void DPad::apply(bool ignoreSets)
{
    m_delayEnd = NEVER;
    m_appliedDirection = m_direction;

    const int previous = m_active;
    m_active = activeButtons();
    for (const bool pressed : {false, true})
    {
        const int changed = pressed ? (m_active & ~previous) : (previous & ~m_active);
        for (auto &item : m_buttons)
        {
            if (changed & (1 << item.first))
                item.second->event(pressed, ignoreSets);
        }
    }
}

// ---------------------------------------------------------------- Axis

Axis::Axis(const AxisConfig &config, std::unique_ptr<Button> negative, std::unique_ptr<Button> positive)
    : m_config(config)
    , m_throttle(config.throttle)
{
    m_sides[0].button = std::move(negative);
    m_sides[1].button = std::move(positive);
}

void Axis::connect(bool positive, DPad &dpad, int direction)
{
    m_sides[positive].dpad = &dpad;
    m_sides[positive].direction = direction;
}

int Axis::throttled(int value) const
{
    switch (m_throttle)
    {
    case Throttle::NegativeHalf:
        return -std::abs(value);
    case Throttle::Negative:
        return (value + AXIS_MIN) / 2;
    case Throttle::Positive:
        return (value + AXIS_MAX) / 2;
    case Throttle::PositiveHalf:
        return std::abs(value);
    case Throttle::Normal:
        break;
    }
    return value;
}

void Axis::send(Side &side, bool pressed, bool ignoreSets)
{
    if (side.dpad)
        side.dpad->updateDirection(side.direction, pressed, ignoreSets);
    else
        side.button->event(pressed, ignoreSets);
}

void Axis::update(int value, bool ignoreSets)
{
    const int current = throttled(std::clamp(value, AXIS_MIN, AXIS_MAX));
    Side *side = std::abs(current) > m_config.deadZone ? &m_sides[current > 0] : nullptr;

    Distances distances;
    distances.zone = distances.mouse =
        ratio(std::abs(current) - m_config.deadZone, static_cast<double>(m_config.maxZone) - m_config.deadZone);
    distances.previousRaw = m_raw;
    distances.raw = m_raw = std::clamp(current / std::max(1.0, static_cast<double>(m_config.maxZone)), -1.0, 1.0);

    if (m_active && m_active != side)
    {
        m_active->button->setDistances({0.0, 0.0, 0.0, 0.0});
        send(*m_active, false, ignoreSets);
    }
    m_active = side;
    if (side)
    {
        side->button->setDistances(distances);
        send(*side, true, ignoreSets);
    }
}

void Axis::reset()
{
    m_active = nullptr;
    m_raw = 0.0;
}

// --------------------------------------------------------------- Stick

Stick::Stick(Context &context, const StickConfig &config, ButtonMap buttons, std::unique_ptr<Button> modifier)
    : m_context(context)
    , m_config(config)
    , m_buttons(std::move(buttons))
    , m_modifier(std::move(modifier))
{
}

bool Stick::isOutsideDeadZone() const { return std::hypot(m_x, m_y) > m_config.deadZone; }

/** @returns 1-8, clockwise starting with up, or 0 inside of the dead zone */
int Stick::calculateDirection() const
{
    if (!isOutsideDeadZone())
        return 0;

    double bearing = std::atan2(m_x, -m_y) * DEGREES;
    if (bearing < 0.0)
        bearing += 360.0;

    if (m_config.mode == DirectionMode::FourWayDiagonal)
        return 2 * (static_cast<int>(bearing / 90.0) % 4) + 2;

    const double range = m_config.mode == DirectionMode::FourWayCardinal ? 90.0 : cardinalRange();
    const double shifted = std::fmod(bearing + range / 2, 360.0);
    const int quarter = static_cast<int>(shifted / 90.0) % 4;
    return 2 * quarter + (shifted - 90.0 * quarter < range ? 1 : 2);
}

Stick::Active Stick::calculateButtons(int direction) const
{
    Active result;
    if (isDiagonal(direction))
    {
        if (m_config.mode != DirectionMode::Standard)
        {
            result.diagonal = direction;
            return result;
        }
        result.horizontal = direction < StickDown ? StickRight : StickLeft;
        result.vertical = (direction == 2 || direction == 8) ? StickUp : StickDown;
    } else if (direction == StickRight || direction == StickLeft)
    {
        result.horizontal = direction;
    } else
    {
        result.vertical = direction;
    }
    return result;
}

void Stick::update(int x, int y, bool ignoreSets)
{
    m_previousX = m_x;
    m_previousY = m_y;
    m_x = x;
    m_y = y;

    if (ignoreSets || m_config.delay == 0)
    {
        apply(ignoreSets);
        return;
    }

    if (calculateDirection() != m_direction)
    {
        if (m_delayEnd == NEVER)
            m_delayEnd = m_context.now + m_config.delay;
    } else
    {
        // Still (or again) the same direction, only the distance has changed
        apply(false);
    }
}

void Stick::poll()
{
    if (m_context.now >= m_delayEnd)
        apply(false);
}

void Stick::reset()
{
    m_x = m_y = m_previousX = m_previousY = 0.0;
    m_direction = 0;
    m_active = Active();
    m_delayEnd = NEVER;
}

void Stick::apply(bool ignoreSets)
{
    m_delayEnd = NEVER;
    m_direction = calculateDirection();

    const Active previous = m_active;
    m_active = calculateButtons(m_direction);
    const int previousButtons[] = {previous.horizontal, previous.vertical, previous.diagonal};
    const int buttons[] = {m_active.horizontal, m_active.vertical, m_active.diagonal};

    for (int i = 0; i < 3; i++)
    {
        if (previousButtons[i] != 0 && previousButtons[i] != buttons[i])
        {
            Button &button = *m_buttons.at(previousButtons[i]);
            Distances released = {0.0, 0.0, 0.0, 0.0, springRatio(false), springRatio(true)};
            button.setDistances(released);
            button.event(false, ignoreSets);
        }
    }

    // The modifier is pressed before and released after the directions
    const double distance = std::hypot(m_x, m_y);
    const bool modifierActive = m_direction != 0 && (m_config.modifierZoneInverted ? distance < m_config.modifierZone
                                                                                   : distance > m_config.modifierZone);
    Distances modifier;
    modifier.zone = modifier.mouse = isDiagonal(m_direction) || m_direction == 0
                                         ? radialDistance()
                                         : axisDistance(m_direction == StickUp || m_direction == StickDown, false);
    modifier.raw = std::min(1.0, distance / m_config.maxZone);
    modifier.previousRaw = std::min(1.0, std::hypot(m_previousX, m_previousY) / m_config.maxZone);
    m_modifier->setDistances(modifier);
    m_modifier->event(modifierActive, ignoreSets);

    for (const int index : buttons)
    {
        if (index == 0)
            continue;
        Button &button = *m_buttons.at(index);
        button.setDistances(calculateDistances(index));
        button.event(true, ignoreSets);
    }
}

Distances Stick::calculateDistances(int button) const
{
    Distances result;
    result.springX = isDiagonal(button) ? 0.0 : springRatio(false);
    result.springY = isDiagonal(button) ? 0.0 : springRatio(true);

    if (isDiagonal(button))
    {
        const double diagonal = diagonalRatio();
        result.zone = radialDistance();
        result.mouse = result.zone * diagonal;
        result.raw = std::min(1.0, std::hypot(m_x, m_y) / m_config.maxZone) * diagonal;
        result.previousRaw = std::min(1.0, std::hypot(m_previousX, m_previousY) / m_config.maxZone) * diagonal;
        return result;
    }

    const bool vertical = (button == StickUp || button == StickDown);
    const bool positive = (button == StickDown || button == StickRight);
    result.zone = isDiagonal(m_direction) ? radialDistance() : axisDistance(vertical, false);
    result.mouse = axisDistance(vertical, true);
    result.raw = sideDistance(vertical ? m_y : m_x, m_config.maxZone, positive);
    result.previousRaw = sideDistance(vertical ? m_previousY : m_previousX, m_config.maxZone, positive);
    return result;
}

/**
 * @brief Compensates sticks with a square range, which reach larger distances in the corners.
 * @returns divisor for all positions, at least 1.0
 */
double Stick::squareAdjustment() const
{
    const double distance = std::hypot(m_x, m_y);
    if (distance == 0.0)
        return 1.0;
    const double full = distance / std::max(std::fabs(m_x), std::fabs(m_y));
    return (full - 1.0) * m_config.squareStick + 1.0;
}

double Stick::axisDistance(bool vertical, bool interpolate) const
{
    const double distance = std::hypot(m_x, m_y);
    if (distance == 0.0)
        return 0.0;

    const double value = std::fabs(vertical ? m_y : m_x);
    const double adjustment = squareAdjustment();
    double deadZone = std::floor(m_config.deadZone * value / distance + 0.5) / adjustment;
    if (interpolate)
    {
        // Start with zero at the border of the diagonal zone instead of jumping to a larger value
        deadZone = std::max(deadZone, distance * std::sin(cardinalRange() / 2 / DEGREES));
    }
    return ratio(value / adjustment - deadZone, m_config.maxZone - deadZone);
}

double Stick::radialDistance() const
{
    const double adjustment = squareAdjustment();
    const double deadZone = m_config.deadZone / adjustment;
    return ratio(std::hypot(m_x, m_y) / adjustment - deadZone, m_config.maxZone - deadZone);
}

/** @returns 1.0 exactly between two cardinal directions, 0.0 if only one axis is used */
double Stick::diagonalRatio() const
{
    const double x = std::fabs(m_x);
    const double y = std::fabs(m_y);
    return std::atan2(std::min(x, y), std::max(x, y)) * DEGREES / 45.0;
}

/** @brief Distributes the release radius of springs to both axes. */
double Stick::springRatio(bool vertical) const
{
    double x = m_x;
    double y = m_y;
    if (x == 0.0 && y == 0.0)
    {
        x = m_previousX;
        y = m_previousY;
    }
    const double distance = std::hypot(x, y);
    if (distance == 0.0 || m_config.deadZone == 0)
        return 0.0;

    const double diagonalDeadZone =
        m_config.diagonalRange < 90 ? m_config.deadZone * std::sin(cardinalRange() / 2 / DEGREES) : 0.0;
    const double deadZone = m_config.deadZone * std::fabs(vertical ? y : x) / distance;
    return ratio(deadZone - diagonalDeadZone, m_config.deadZone - diagonalDeadZone);
}

// -------------------------------------------------------------- Device

Device::Device(Context &context, Profile profile, int startSet, const std::string &guid)
    : m_context(context)
    , m_profile(std::move(profile))
    , m_current(std::clamp(startSet, 0, NUMBER_OF_SETS - 1))
{
    for (const auto &stick : m_profile.sticks)
    {
        m_stickByAxis[stick.second.x] = stick.first;
        m_stickByAxis[stick.second.y] = stick.first;
    }
    for (const auto &dpad : m_profile.vdpads)
    {
        for (const VDPadInput &input : dpad.second)
        {
            if (input.button >= 0)
                m_dpadByButton[input.button].push_back({dpad.first, input.direction});
        }
    }

    for (const StickCalibration &calibration : m_profile.calibrations)
    {
        // The stored ID consists of the GUID and optionally vendor and product
        if (calibration.device.empty() || (!guid.empty() && calibration.device.compare(0, guid.size(), guid) == 0))
            m_calibrations[calibration.stick] = calibration;
    }

    completeProfile();
    for (int i = 0; i < NUMBER_OF_SETS; i++)
        createSet(i);
}

Device::~Device()
{
    for (Button *button : m_sets[m_current].all)
        button->reset();
}

/** @brief Adds missing elements, afterwards all sets contain the same ones. */
void Device::completeProfile()
{
    SetConfig all;
    for (const SetConfig &set : m_profile.sets)
    {
        for (const auto &item : set.buttons)
            all.buttons[item.first];
        for (const auto &item : set.axes)
            all.axes[item.first];
        for (const auto &item : set.dpads)
            all.dpads[item.first];
    }
    for (const auto &stick : m_profile.sticks)
        all.sticks[stick.first];
    for (const auto &dpad : m_profile.vdpads)
    {
        all.vdpads[dpad.first];
        for (const VDPadInput &input : dpad.second)
        {
            if (input.axis >= 0)
                all.axes[input.axis];
        }
    }
    for (const auto &item : m_stickByAxis)
        all.axes.erase(item.first);
    for (const auto &item : m_dpadByButton)
        all.buttons.erase(item.first);

    for (SetConfig &set : m_profile.sets)
    {
        for (const auto &item : all.buttons)
            set.buttons[item.first];
        for (const auto &item : all.axes)
            set.axes[item.first];
        for (const auto &item : all.sticks)
        {
            StickConfig &stick = set.sticks[item.first];
            for (int direction = 1; direction <= 8; direction++)
                stick.buttons[direction];
        }
        const auto completeDPad = [](DPadConfig &dpad) {
            for (const int direction : {1, 2, 3, 4, 6, 8, 9, 12})
                dpad.buttons[direction];
        };
        for (const auto &item : all.dpads)
            completeDPad(set.dpads[item.first]);
        for (const auto &item : all.vdpads)
            completeDPad(set.vdpads[item.first]);
    }
}

std::unique_ptr<Button> Device::createButton(const ButtonConfig &config, bool analog, Set &set)
{
    ButtonOwner &owner = *this;
    auto button = std::make_unique<Button>(m_context, owner, config, analog, m_profile.keyPressTime);
    set.all.push_back(button.get());
    return button;
}

std::unique_ptr<DPad> Device::createDPad(const DPadConfig &config, Set &set)
{
    ButtonMap buttons;
    for (const int direction : {1, 2, 3, 4, 6, 8, 9, 12})
        buttons[direction] = createButton(config.buttons.at(direction), false, set);
    return std::make_unique<DPad>(m_context, config, std::move(buttons));
}

void Device::createSet(int index)
{
    const SetConfig &config = m_profile.sets[index];
    Set &set = m_sets[index];

    for (const auto &item : config.buttons)
    {
        if (m_dpadByButton.count(item.first) == 0)
            set.buttons[item.first] = createButton(item.second, false, set);
    }
    for (const auto &item : config.axes)
    {
        if (m_stickByAxis.count(item.first) != 0)
            continue;
        auto negative = createButton(item.second.negative, true, set);
        auto positive = createButton(item.second.positive, true, set);
        set.axes[item.first] = std::make_unique<Axis>(item.second, std::move(negative), std::move(positive));
    }
    for (const auto &item : m_profile.sticks)
    {
        const StickConfig &stick = config.sticks.at(item.first);
        ButtonMap buttons;
        for (int direction = 1; direction <= 8; direction++)
            buttons[direction] = createButton(stick.buttons.at(direction), true, set);
        auto modifier = createButton(stick.modifier, true, set);
        set.sticks[item.first] = std::make_unique<Stick>(m_context, stick, std::move(buttons), std::move(modifier));
    }
    for (const auto &item : config.dpads)
        set.dpads[item.first] = createDPad(item.second, set);
    for (const auto &item : m_profile.vdpads)
    {
        set.vdpads[item.first] = createDPad(config.vdpads.at(item.first), set);
        for (const VDPadInput &input : item.second)
        {
            const auto axis = set.axes.find(input.axis);
            if (axis != set.axes.end())
                axis->second->connect(input.positive, *set.vdpads[item.first], input.direction);
        }
    }
}

void Device::button(int index, bool pressed)
{
    m_buttons[index] = pressed;
    updateButton(m_sets[m_current], index, pressed, false);
    applyRequests();
}

void Device::axis(int index, int value)
{
    m_axes[index] = value;
    const auto stick = m_stickByAxis.find(index);
    if (stick != m_stickByAxis.end())
    {
        m_movedSticks[stick->second] = true;
        return;
    }
    const auto axis = m_sets[m_current].axes.find(index);
    if (axis != m_sets[m_current].axes.end())
        axis->second->update(value, false);
    applyRequests();
}

void Device::hat(int index, int direction)
{
    m_hats[index] = direction;
    const auto dpad = m_sets[m_current].dpads.find(index);
    if (dpad != m_sets[m_current].dpads.end())
        dpad->second->update(direction, false);
    applyRequests();
}

void Device::flush()
{
    const std::map<int, bool> moved = std::move(m_movedSticks);
    m_movedSticks.clear();
    for (const auto &item : moved)
    {
        updateStick(m_sets[m_current], item.first, false);
        applyRequests();
    }
}

void Device::setInitialAxis(int index, int value)
{
    m_axes[index] = value;
    if (m_profile.gameController || value > TRIGGER_REST)
        return;
    for (int i = 0; i < NUMBER_OF_SETS; i++)
    {
        const auto axis = m_sets[i].axes.find(index);
        if (axis != m_sets[i].axes.end() && !m_profile.sets[i].axes.at(index).throttleSet)
            axis->second->setThrottle(Throttle::Positive);
    }
}

void Device::updateButton(Set &set, int index, bool pressed, bool ignoreSets)
{
    const auto links = m_dpadByButton.find(index);
    if (links != m_dpadByButton.end())
    {
        for (const DPadLink &link : links->second)
            set.vdpads.at(link.dpad)->updateDirection(link.direction, pressed, ignoreSets);
        return;
    }
    const auto button = set.buttons.find(index);
    if (button != set.buttons.end())
        button->second->event(pressed, ignoreSets);
}

void Device::updateStick(Set &set, int index, bool ignoreSets)
{
    const StickAxes &axes = m_profile.sticks.at(index);
    double x = m_axes[axes.x];
    double y = m_axes[axes.y];
    const auto calibration = m_calibrations.find(index);
    if (calibration != m_calibrations.end())
    {
        x = x * calibration->second.gainX + calibration->second.offsetX;
        y = y * calibration->second.gainY + calibration->second.offsetY;
    }
    x = std::clamp(x, static_cast<double>(AXIS_MIN), static_cast<double>(AXIS_MAX));
    y = std::clamp(y, static_cast<double>(AXIS_MIN), static_cast<double>(AXIS_MAX));
    set.sticks.at(index)->update(static_cast<int>(x), static_cast<int>(y), ignoreSets);
}

/** @brief Sends the current state of the controller to a set that was not used before. */
void Device::replay(Set &set)
{
    for (const auto &item : m_buttons)
        updateButton(set, item.first, item.second, true);
    for (const auto &item : set.axes)
    {
        const auto value = m_axes.find(item.first);
        if (value != m_axes.end())
            item.second->update(value->second, true);
    }
    for (const auto &item : set.sticks)
        updateStick(set, item.first, true);
    for (const auto &item : set.dpads)
        item.second->update(m_hats[item.first], true);
}

void Device::changeSet(int index)
{
    Set &previous = m_sets[m_current];
    Set &next = m_sets[index];

    for (std::size_t i = 0; i < previous.all.size(); i++)
    {
        Button &button = *previous.all[i];
        Button &counterpart = *next.all[i];
        const bool returnLater = button.isWhileHeld() && button.isDown();
        button.event(false, true);
        button.reset();
        if (returnLater && counterpart.config().setCondition == SetCondition::WhileHeld)
            counterpart.setWhileHeld();
    }
    for (const auto &item : previous.axes)
        item.second->reset();
    for (const auto &item : previous.sticks)
        item.second->reset();
    for (const auto &item : previous.dpads)
        item.second->reset();
    for (const auto &item : previous.vdpads)
        item.second->reset();

    m_current = index;
    m_requestedSet = -1;
    m_movedSticks.clear();
    logMessage(LogLevel::Info, "Set " + std::to_string(index + 1));
    replay(next);
}

void Device::applyRequests()
{
    // Buttons that are pressed again in the new set ignore their set changes,
    // but slots can request one immediately. Do not loop forever.
    for (int i = 0; i < NUMBER_OF_SETS && m_requestedSet >= 0; i++)
    {
        const int requested = m_requestedSet;
        m_requestedSet = -1;
        if (requested != m_current)
            changeSet(requested);
    }
}

void Device::poll()
{
    Set &set = m_sets[m_current];
    for (const auto &item : set.sticks)
        item.second->poll();
    for (const auto &item : set.dpads)
        item.second->poll();
    for (const auto &item : set.vdpads)
        item.second->poll();
    for (Button *button : set.all)
        button->poll();
    applyRequests();
}

Millis Device::deadline() const
{
    const Set &set = m_sets[m_current];
    Millis result = NEVER;
    for (const auto &item : set.sticks)
        result = std::min(result, item.second->deadline());
    for (const auto &item : set.dpads)
        result = std::min(result, item.second->deadline());
    for (const auto &item : set.vdpads)
        result = std::min(result, item.second->deadline());
    for (const Button *button : set.all)
        result = std::min(result, button->deadline());
    return result;
}

std::string Device::takeProfileRequest()
{
    std::string result;
    result.swap(m_requestedProfile);
    return result;
}

} // namespace amx
