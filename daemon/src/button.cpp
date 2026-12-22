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

#include "button.h"

#include <algorithm>
#include <cmath>

namespace amx {

namespace {

const double HALF_PI = 1.57079632679489661923;

const int WHEEL_UP = 4;
const int WHEEL_DOWN = 5;
const int WHEEL_LEFT = 6;
const int WHEEL_RIGHT = 7;

bool isWheel(int button) { return button >= WHEEL_UP && button <= WHEEL_RIGHT; }

} // namespace

Button::Button(Context &context, ButtonOwner &owner, const ButtonConfig &config, bool analog, int keyPressTime)
    : m_context(context)
    , m_owner(owner)
    , m_config(config)
    , m_analog(analog)
    , m_defaultKeyPressTime(keyPressTime)
{
}

Button::~Button() { reset(); }

// ---------------------------------------------------------------- input

void Button::event(bool pressed, bool ignoreSets)
{
    if (pressed == m_down)
    {
        if (m_pressed && !m_config.turbo)
        {
            updateAccelerationDistances();
            updateDistanceZone();
        }
        return;
    }

    m_down = pressed;
    bool activePress = pressed;
    if (!m_config.toggle)
    {
        m_pressed = pressed;
    } else if (pressed)
    {
        m_toggled = !m_toggled;
        activePress = !m_pressed;
        m_pressed = true;
    } else if (!m_toggled)
    {
        m_pressed = false;
    }

    if (m_pressed && activePress)
        press(ignoreSets);
    else if (!m_pressed && !activePress)
        release(ignoreSets);
    else if (!m_config.turbo)
        updateDistanceZone();
}

void Button::setDistances(const Distances &distances)
{
    m_distances = distances;
    if (distances.mouse > 0.0)
        m_lastMouseDistance = distances.mouse;
}

void Button::press(bool ignoreSets)
{
    if (m_config.cycleReset && m_pressTime != NEVER && m_context.now - m_pressTime >= m_config.cycleResetInterval)
    {
        m_position = 0;
        m_previousCycle = -1;
        m_cycle = -1;
    }
    m_pressTime = m_holdStart = m_heldStart = m_context.now;

    m_acceleration = Acceleration();
    m_acceleration.last = m_acceleration.start = m_distances.previousRaw;
    m_acceleration.current = m_distances.raw;
    m_acceleration.startTime = m_context.now;

    if (!ignoreSets && m_config.setCondition == SetCondition::WhileHeld && !m_whileHeld)
    {
        m_whileHeld = true;
        m_waitsForSet = true;
        m_owner.requestSet(m_config.setSelection);
        return;
    }

    if (m_release >= 0)
    {
        // The actions of the previous release are still running, stop them
        stopTimers();
        releaseActive();
        m_release = -1;
        rewind();
    }

    if (m_config.turbo)
    {
        startTurbo();
        return;
    }

    if (m_keyPressActive)
        return; // The sequence of the previous press is not finished yet, continue it

    if (m_pause >= 0)
    {
        // Pressed again while the previous sequence waits, start from the beginning
        m_pause = -1;
        m_position = segmentStart();
        m_distance = -1;
    }
    run();
}

void Button::release(bool ignoreSets)
{
    m_ignoreSets = ignoreSets;

    if (m_waitsForSet)
    {
        m_waitsForSet = false;
        changeSetAfterRelease();
        return;
    }

    if (m_turboActive)
    {
        m_turboActive = false;
        if (!m_turboDown)
        {
            changeSetAfterRelease();
            return;
        }
        m_turboDown = false;
        stopTimers();
    }

    if (m_hold >= 0)
    {
        // Released too early for the hold action
        m_hold = -1;
        skipActions();
        advance();
        m_hold = -1;
    }

    if (!isWaiting())
        finishRelease();
}

void Button::finishRelease()
{
    stopTimers();
    releaseActive();

    if (m_release < 0)
    {
        startReleaseActions();
        if (m_release >= 0)
            return; // continues in poll()
    } else
    {
        m_release = -1;
    }

    rewind();
    if (!m_pressed)
        changeSetAfterRelease();
}

void Button::changeSetAfterRelease()
{
    const bool wasHeld = m_whileHeld;
    m_whileHeld = false;
    if (m_ignoreSets || m_config.setCondition == SetCondition::Disabled)
        return;
    if (m_config.setCondition != SetCondition::WhileHeld || wasHeld)
        m_owner.requestSet(m_config.setSelection);
}

/** @brief Runs the actions behind the release slot that matches to the time the button was held. */
void Button::startReleaseActions()
{
    const Millis heldTime = m_context.now - m_heldStart;
    Millis requiredTime = 0;
    int found = -1;
    for (int i = segmentStart(); i < static_cast<int>(m_config.slots.size()); i++)
    {
        const Slot &slot = m_config.slots[i];
        if (slot.mode == Slot::Mode::Cycle)
            break;
        if (slot.mode != Slot::Mode::Release)
            continue;
        requiredTime += slot.code;
        if (requiredTime > heldTime)
            break;
        found = i;
    }
    if (found < 0)
        return;

    m_release = found;
    m_position = found + 1;
    advance();
    m_hold = -1;
    m_delay = -1;
    if (!isWaiting())
    {
        releaseActive();
        m_release = -1;
    }
}

/** @brief Selects the first action of the next press. */
void Button::rewind()
{
    const int count = static_cast<int>(m_config.slots.size());
    const bool started = m_position != segmentStart();
    m_distance = -1;
    m_keyPress = -1;

    if (m_cycle < 0 && started)
    {
        // Some actions have not been reached, there could be a cycle between them
        for (int i = m_position; i < count && m_cycle < 0; i++)
        {
            if (m_config.slots[i].mode == Slot::Mode::Cycle)
                m_cycle = i;
        }
    }

    if (m_cycle >= 0 && m_cycle + 1 < count)
        m_previousCycle = m_cycle;
    else if (started)
        m_previousCycle = -1;
    m_cycle = -1;
    m_position = segmentStart();
}

void Button::reset()
{
    stopTimers();
    m_ignoreSets = true;

    // Slots which change the set must not do it now
    m_active.erase(std::remove_if(m_active.begin(), m_active.end(),
                                  [](const Slot *slot) { return slot->mode == Slot::Mode::SetChange; }),
                   m_active.end());
    releaseActive();

    m_down = m_pressed = m_toggled = m_whileHeld = m_waitsForSet = false;
    m_turboActive = m_turboDown = false;
    m_position = 0;
    m_previousCycle = m_cycle = m_distance = m_release = m_keyPress = -1;
    m_acceleration = Acceleration();
}

// ------------------------------------------------------------- sequence

void Button::run()
{
    if (m_position == segmentStart())
    {
        const int zone = findDistanceZone();
        if (zone >= 0)
        {
            m_distance = zone;
            m_position = zone + 1;
        }
    }
    advance();
}

/** @brief Executes actions until one of them has to wait or the sequence ends. */
void Button::advance()
{
    const int count = static_cast<int>(m_config.slots.size());
    bool waitForKeyPress = false;
    bool stop = false;
    m_cycle = -1;

    const auto finishKeyPress = [&]() {
        // Active keys have to be released before the current action
        m_position--;
        waitForKeyPress = true;
        stop = true;
    };

    while (m_position < count && !stop)
    {
        const int index = m_position++;
        const Slot &slot = m_config.slots[index];
        switch (slot.mode)
        {
        case Slot::Mode::Keyboard:
        case Slot::Mode::MouseButton:
        case Slot::Mode::MouseMovement:
        case Slot::Mode::MouseSpeedMod:
        case Slot::Mode::SetChange:
        case Slot::Mode::Mix:
            activate(slot);
            break;
        case Slot::Mode::TextEntry:
            m_context.typeText(slot.text);
            break;
        case Slot::Mode::Execute:
            m_context.output.execute(slot.text, slot.arguments);
            break;
        case Slot::Mode::Pause:
            if (!m_active.empty())
            {
                finishKeyPress();
            } else if (slot.code > 0)
            {
                m_pause = index;
                m_pauseStart = m_context.now;
                stop = true;
            }
            break;
        case Slot::Mode::Hold:
            m_hold = index;
            stop = true;
            break;
        case Slot::Mode::Delay:
            m_delay = index;
            m_delayStart = m_context.now;
            stop = true;
            break;
        case Slot::Mode::Cycle:
            m_cycle = index;
            stop = true;
            break;
        case Slot::Mode::Distance:
            stop = true;
            break;
        case Slot::Mode::Release:
            if (m_release < 0)
                skipActions();
            else if (m_active.empty())
                stop = true;
            else
                finishKeyPress();
            break;
        case Slot::Mode::KeyPress:
            if (m_active.empty())
            {
                m_keyPress = index;
                waitForKeyPress = true;
            } else
            {
                finishKeyPress();
            }
            break;
        case Slot::Mode::LoadProfile:
            releaseActive();
            m_position = count;
            stop = true;
            m_owner.requestProfile(slot.text);
            break;
        }
    }

    if (waitForKeyPress && !m_active.empty())
    {
        m_keyPressActive = true;
        m_keyPressStart = m_context.now;
    }
}

/** @brief Continues after a timer has finished. */
void Button::continueSequence()
{
    advance();
    const bool released = !m_pressed || m_release >= 0;
    if (!released)
        return;
    if (m_hold >= 0)
    {
        m_hold = -1;
        if (m_release < 0)
        {
            skipActions();
            advance();
            m_hold = -1;
        }
    }
    if (!isWaiting())
        finishRelease();
}

/** @brief Skips all actions up to the next one that starts a new part of the sequence. */
void Button::skipActions()
{
    while (m_position < static_cast<int>(m_config.slots.size()))
    {
        const Slot::Mode mode = m_config.slots[m_position].mode;
        if (mode == Slot::Mode::Cycle || mode == Slot::Mode::Hold || mode == Slot::Mode::Release)
            break;
        m_position++;
    }
}

void Button::stopTimers()
{
    m_pause = m_hold = m_delay = -1;
    m_keyPressActive = false;
}

int Button::keyPressTime() const
{
    const int time = m_keyPress >= 0 ? m_config.slots[m_keyPress].code : 0;
    return time > 0 ? time : m_defaultKeyPressTime;
}

void Button::poll()
{
    const Millis now = m_context.now;

    if (m_keyPressActive)
    {
        if (now - m_keyPressStart >= keyPressTime())
        {
            m_keyPressActive = false;
            m_keyPress = -1;
            releaseActive();
            continueSequence();
        }
    } else if (m_pause >= 0)
    {
        if (now - m_pauseStart >= m_config.slots[m_pause].code)
        {
            m_pause = -1;
            continueSequence();
        }
    } else if (m_hold >= 0)
    {
        if (now - m_holdStart > m_config.slots[m_hold].code)
        {
            m_hold = -1;
            m_holdStart = now;
            releaseActive();
            continueSequence();
        }
    } else if (m_delay >= 0 && now - m_delayStart > m_config.slots[m_delay].code)
    {
        m_delay = -1;
        continueSequence();
    }

    if (m_turboActive && now >= turboDeadline())
        toggleTurbo();

    for (Wheel &wheel : m_wheels)
    {
        if (now - wheel.lastEvent < wheelInterval(wheel.button))
            continue;
        wheel.lastEvent = now;
        scroll(wheel.button);
    }
}

Millis Button::deadline() const
{
    Millis result = NEVER;
    if (m_keyPressActive)
        result = m_keyPressStart + keyPressTime();
    else if (m_pause >= 0)
        result = m_pauseStart + m_config.slots[m_pause].code;
    else if (m_hold >= 0)
        result = m_holdStart + m_config.slots[m_hold].code + 1;
    else if (m_delay >= 0)
        result = m_delayStart + m_config.slots[m_delay].code + 1;

    if (m_turboActive)
        result = std::min(result, turboDeadline());
    for (const Wheel &wheel : m_wheels)
        result = std::min(result, wheel.lastEvent + wheelInterval(wheel.button));
    return result;
}

// ------------------------------------------------------- distance zones

/** @returns index of the distance slot whose zone was reached or -1 */
int Button::findDistanceZone() const
{
    const double current = m_analog ? m_distances.zone : 1.0;
    double limit = 0.0;
    int result = -1;
    for (int i = segmentStart(); i < static_cast<int>(m_config.slots.size()); i++)
    {
        const Slot &slot = m_config.slots[i];
        if (slot.mode == Slot::Mode::Cycle)
            break;
        if (slot.mode != Slot::Mode::Distance)
            continue;
        limit += slot.code / 100.0;
        if (current < limit)
            break;
        result = i;
    }
    return result;
}

void Button::updateDistanceZone()
{
    if (m_waitsForSet)
        return;
    const int zone = findDistanceZone();
    if (zone == m_distance)
        return;

    m_pause = m_hold = m_delay = -1;
    releaseActive();
    m_distance = zone;
    m_position = zone >= 0 ? zone + 1 : segmentStart();
    m_holdStart = m_heldStart = m_context.now;
    if (!m_keyPressActive)
        advance();
}

// -------------------------------------------------------------- actions

void Button::activate(const Slot &slot)
{
    switch (slot.mode)
    {
    case Slot::Mode::Keyboard:
        m_context.pressKey(slot.code);
        break;
    case Slot::Mode::Mix:
        for (const Slot &key : slot.mix)
            m_context.pressKey(key.code);
        break;
    case Slot::Mode::MouseButton:
        if (isWheel(slot.code))
        {
            scroll(slot.code);
            m_wheels.push_back({slot.code, m_context.now});
        } else
        {
            m_context.pressMouseButton(slot.code);
        }
        break;
    case Slot::Mode::MouseMovement:
        m_context.mouse.start(*this, slot.code);
        break;
    case Slot::Mode::MouseSpeedMod:
        m_context.mouse.addSpeedModifier(slot.code * 0.01);
        break;
    default:
        break;
    }
    m_active.push_back(&slot);
}

void Button::deactivate(const Slot &slot)
{
    switch (slot.mode)
    {
    case Slot::Mode::Keyboard:
        m_context.releaseKey(slot.code);
        break;
    case Slot::Mode::Mix:
        for (auto key = slot.mix.rbegin(); key != slot.mix.rend(); ++key)
            m_context.releaseKey(key->code);
        break;
    case Slot::Mode::MouseButton:
        if (isWheel(slot.code))
            m_wheels.clear();
        else
            m_context.releaseMouseButton(slot.code);
        break;
    case Slot::Mode::MouseMovement:
        m_context.mouse.stop(*this, slot.code);
        break;
    case Slot::Mode::MouseSpeedMod:
        m_context.mouse.removeSpeedModifier();
        break;
    case Slot::Mode::SetChange:
        m_owner.requestSet(slot.code);
        break;
    default:
        break;
    }
}

void Button::releaseActive()
{
    m_wheels.clear();

    std::vector<const Slot *> active;
    active.swap(m_active);
    for (auto slot = active.rbegin(); slot != active.rend(); ++slot)
        deactivate(**slot);
}

void Button::scroll(int button)
{
    const int x = (button == WHEEL_RIGHT) - (button == WHEEL_LEFT);
    const int y = (button == WHEEL_UP) - (button == WHEEL_DOWN);
    m_context.output.wheel(x, y);
}

int Button::wheelInterval(int button) const
{
    const int speed = button < WHEEL_LEFT ? m_config.wheelSpeedY : m_config.wheelSpeedX;
    const double distance = m_analog ? std::max(m_distances.mouse, 0.01) : 1.0;
    return static_cast<int>(1000 / speed / distance);
}

// ---------------------------------------------------------------- turbo

void Button::startTurbo()
{
    m_turboActive = true;
    m_turboDown = true;
    m_turboStart = m_context.now;
    run();
}

void Button::toggleTurbo()
{
    m_turboDown = !m_turboDown;
    m_turboStart = m_context.now;
    if (m_turboDown)
        run();
    else
        finishRelease();
}

Millis Button::turboDeadline() const
{
    const double interval = m_config.turboInterval;
    const double distance = m_distances.mouse;
    double time = interval / 2;
    if (m_analog && m_config.turboMode == TurboMode::Gradient)
    {
        if (m_turboDown && distance >= 1.0)
            return NEVER;
        time = interval * (m_turboDown ? distance : 1.0 - distance);
    } else if (m_analog && m_config.turboMode == TurboMode::Pulse && !m_turboDown)
    {
        time = interval / std::max(distance, 0.01) / 2;
    }
    return m_turboStart + std::max<Millis>(1, std::llround(time));
}

// ---------------------------------------------------------------- mouse

double Button::mouseDistance() const
{
    if (m_analog)
        return m_distances.mouse;
    return m_pressed ? 1.0 : 0.0;
}

double Button::springReleaseDistance(bool vertical) const
{
    const double radius = m_config.springReleaseRadius * 0.01 * (vertical ? m_distances.springY : m_distances.springX);
    return std::min(radius, m_lastMouseDistance);
}

void Button::updateAccelerationDistances()
{
    Acceleration &state = m_acceleration;
    if (state.updateLast)
        state.last = state.current;
    if (state.updateStart)
        state.start = state.last;
    state.updateLast = state.updateStart = false;
    state.previousMultiplier = state.nextPreviousMultiplier;
    state.nextPreviousMultiplier = 0.0;
    state.current = m_distances.raw;
}

void Button::prepareAcceleration()
{
    if (!m_analog || !m_config.extraAcceleration)
        return;
    updateAccelerationDistances();
    m_acceleration.updateLast = m_acceleration.updateStart = true;
}

/**
 * @param travel Distance of the fast movement
 * @param progress Ratio between 0.0 (start multiplier) and 1.0 (maximum)
 */
double Button::accelerationMultiplier(double travel, double &progress) const
{
    const double maximum = m_config.accelMultiplier;
    const double minimum = std::min(maximum, std::max(1.0, maximum * m_config.accelStart * 0.01));
    const double minTravel = m_config.accelMinThreshold * 0.01;
    const double maxTravel = m_config.accelMaxThreshold * 0.01;

    progress = maxTravel > minTravel ? std::clamp((travel - minTravel) / (maxTravel - minTravel), 0.0, 1.0) : 1.0;
    switch (m_config.accelCurve)
    {
    case AccelCurve::EaseOutSine:
        progress = std::sin(progress * HALF_PI);
        break;
    case AccelCurve::EaseOutQuad:
        progress = -progress * (progress - 2.0);
        break;
    case AccelCurve::EaseOutCubic:
        progress = std::pow(progress - 1.0, 3) + 1.0;
        break;
    case AccelCurve::Linear:
        break;
    }
    return (maximum - minimum) * progress + minimum;
}

double Button::applyAcceleration(double speed)
{
    if (!m_analog || !m_config.extraAcceleration)
        return speed;

    Acceleration &state = m_acceleration;
    const double raw = m_distances.raw;
    const double minTravel = m_config.accelMinThreshold * 0.01;
    const double maxTravel = m_config.accelMaxThreshold * 0.01;
    const double moved = raw - state.last;
    const double movedSinceStart = raw - state.start;
    double progress = 0.0;

    if (std::fabs(moved) >= minTravel && (moved >= 0) == (raw >= 0))
    {
        // Fast movement away from the center
        double travel = std::min(maxTravel, std::fabs(moved));
        if (state.multiplier > 1.0 && state.previousMultiplier == 0.0)
            travel = std::min(maxTravel, travel + minTravel);

        state.multiplier = accelerationMultiplier(travel, progress);
        state.nextPreviousMultiplier = state.multiplier;
        state.travel = travel;
        state.startTime = m_context.now;
        return speed * state.multiplier;
    }

    if (m_config.accelDuration > 0.0 && state.multiplier > 0.0 && std::fabs(movedSinceStart) < std::max(0.05, minTravel))
    {
        // The movement stopped, slowly reduce the acceleration
        double travel = state.travel;
        if ((movedSinceStart >= 0) != (raw >= 0))
            travel = std::max(travel - std::fabs(movedSinceStart), minTravel);

        const double multiplier = accelerationMultiplier(travel, progress);
        const double duration = m_config.accelDuration * progress;
        const double elapsed = (m_context.now - state.startTime) * 0.001;
        if (elapsed < duration)
        {
            state.updateStart = false;
            state.nextPreviousMultiplier = state.multiplier;
            return speed * ((1.0 - multiplier) * std::pow(elapsed / duration, 3) + multiplier);
        }
    }

    state.multiplier = 0.0;
    state.previousMultiplier = state.nextPreviousMultiplier = 0.0;
    state.travel = 0.0;
    return speed;
}

} // namespace amx
