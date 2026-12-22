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

#include "mouse.h"
#include "button.h"
#include "context.h"

#include <algorithm>
#include <cmath>

namespace amx {

namespace {

/** Pixels per second for a mouse speed of one */
const double PIXELS_PER_SPEED = 20.0;
const double MAX_STEP = 127.0;
const double EASING_MULTIPLIER = 1.5;

bool isVertical(int direction) { return direction == MouseUp || direction == MouseDown; }

double sign(int direction) { return (direction == MouseUp || direction == MouseLeft) ? -1.0 : 1.0; }

/** @brief Extracts whole pixels, the rest is stored for the next step. */
int takePixels(double distance, double &remainder)
{
    // Only apply the remainder if the direction did not change
    if ((remainder >= 0) == (distance >= 0))
        distance += remainder;
    distance = std::clamp(distance, -MAX_STEP, MAX_STEP);
    const double pixels = std::trunc(distance);
    remainder = distance - pixels;
    return static_cast<int>(pixels);
}

} // namespace

Mouse::Mouse(Context &context)
    : m_context(context)
{
}

void Mouse::setScreenSize(int width, int height)
{
    m_screenWidth = std::max(width, 1);
    m_screenHeight = std::max(height, 1);
}

void Mouse::start(Button &button, int direction)
{
    const bool idle = m_movements.empty();
    m_movements.push_back({&button, direction, false, m_context.now});

    if (!idle)
        return;

    // Do not wait for the next tick to start the movement
    m_lastTick = m_context.now - m_interval;
    m_nextTick = m_context.now;

    if (button.config().spring)
    {
        // The other axis starts in the center
        Spring &spring = m_released[button.config().springRelative];
        SpringAxis &other = isVertical(direction) ? spring.x : spring.y;
        if (!other.set)
            other.set = true;
    }
}

void Mouse::stop(Button &button, int direction)
{
    const auto it = std::find_if(m_movements.begin(), m_movements.end(), [&](const Movement &movement) {
        return movement.button == &button && movement.direction == direction;
    });
    if (it == m_movements.end())
        return;
    m_movements.erase(it);

    const ButtonConfig &config = button.config();
    if (config.spring)
    {
        Spring &spring = m_released[config.springRelative];
        SpringAxis &axis = isVertical(direction) ? spring.y : spring.x;
        axis.set = true;
        axis.position = 0.0;
        axis.releasePosition = sign(direction) * button.springReleaseDistance(isVertical(direction));
        spring.width = std::max(spring.width, config.springWidth);
        spring.height = std::max(spring.height, config.springHeight);
    }
}

void Mouse::addSpeedModifier(double value)
{
    m_speedModifier = value;
    m_speedModifiers++;
}

void Mouse::removeSpeedModifier()
{
    if (--m_speedModifiers <= 0)
    {
        m_speedModifiers = 0;
        m_speedModifier = 1.0;
    }
}

double Mouse::applyCurve(Movement &movement, double distance)
{
    const ButtonConfig &config = movement.button->config();
    switch (config.mouseCurve)
    {
    case MouseCurve::Linear:
        return distance;
    case MouseCurve::Quadratic:
        return distance * distance;
    case MouseCurve::Cubic:
        return distance * distance * distance;
    case MouseCurve::QuadraticExtreme:
        return distance * distance * (distance >= 0.95 ? 1.5 : 1.0);
    case MouseCurve::Power:
        return std::clamp(std::pow(distance, 1.0 / config.sensitivity), 0.0, 1.0);
    case MouseCurve::Precision:
        if (distance <= 0.4)
            return distance * 0.37;
        if (distance <= 0.75)
            return distance - 0.252;
        return distance * 2.008 - 1.008;
    case MouseCurve::EasingQuadratic:
    case MouseCurve::EasingCubic:
        break;
    }

    if (distance <= 0.75)
    {
        movement.easing = false;
        return distance <= 0.4 ? distance * 0.38 : distance - 0.248;
    }

    if (!movement.easing)
    {
        movement.easing = true;
        movement.easingStart = m_context.now;
    }
    // Gradually increase the speed until the configured duration has passed
    const double progress = std::min((m_context.now - movement.easingStart) * 0.001 / config.easingDuration, 1.0);
    const double exponent = config.mouseCurve == MouseCurve::EasingQuadratic ? 2.0 : 3.0;
    const double multiplier = (EASING_MULTIPLIER - 1.0) * std::pow(progress, exponent) + 1.0;
    return multiplier * distance * 1.33067 - 0.496005;
}

double Mouse::speed(Movement &movement)
{
    const ButtonConfig &config = movement.button->config();
    const double distance = applyCurve(movement, movement.button->mouseDistance()) * m_speedModifier;
    const int speed = isVertical(movement.direction) ? config.mouseSpeedY : config.mouseSpeedX;
    return movement.button->applyAcceleration(distance) * speed * PIXELS_PER_SPEED * sign(movement.direction);
}

void Mouse::moveCursor(double elapsed)
{
    double x = 0.0;
    double y = 0.0;
    for (Movement &movement : m_movements)
    {
        if (movement.button->config().spring)
            continue;
        double &axis = isVertical(movement.direction) ? y : x;
        axis += speed(movement) * elapsed * 0.001;
    }

    const int pixelsX = takePixels(x, m_remainderX);
    const int pixelsY = takePixels(y, m_remainderY);
    if (pixelsX != 0 || pixelsY != 0)
        m_context.output.moveRelative(pixelsX, pixelsY);
}

void Mouse::moveSprings()
{
    bool active[2] = {false, false};
    Spring springs[2] = {m_released[0], m_released[1]};
    m_released[0] = m_released[1] = Spring();

    for (const Movement &movement : m_movements)
    {
        const ButtonConfig &config = movement.button->config();
        if (!config.spring)
            continue;
        active[config.springRelative] = true;
        Spring &spring = springs[config.springRelative];
        SpringAxis &axis = isVertical(movement.direction) ? spring.y : spring.x;
        axis.set = true;
        axis.position = sign(movement.direction) * movement.button->mouseDistance();
        spring.width = std::max(spring.width, config.springWidth);
        spring.height = std::max(spring.height, config.springHeight);
    }

    if (springs[0].isSet())
    {
        if (!active[0])
        {
            springs[0].x.position = springs[0].x.releasePosition;
            springs[0].y.position = springs[0].y.releasePosition;
        }
        moveAbsoluteSpring(springs[0]);
    }
    if (springs[1].isSet())
        moveRelativeSpring(springs[1]);
}

void Mouse::moveAbsoluteSpring(const Spring &spring)
{
    double x = std::clamp(spring.x.position, -1.0, 1.0);
    double y = std::clamp(spring.y.position, -1.0, 1.0);
    if (spring.width >= 2 && spring.height >= 2)
    {
        x *= std::min(1.0, static_cast<double>(spring.width) / m_screenWidth);
        y *= std::min(1.0, static_cast<double>(spring.height) / m_screenHeight);
    }
    m_context.output.moveAbsolute(spring.x.set ? &x : nullptr, spring.y.set ? &y : nullptr);
}

void Mouse::moveRelativeSpring(const Spring &spring)
{
    const bool resized = spring.width >= 2 && spring.height >= 2;
    int targetX = m_relativeX;
    int targetY = m_relativeY;
    if (spring.x.set)
        targetX = static_cast<int>(std::lround(spring.x.position * (resized ? spring.width : m_screenWidth) / 2));
    if (spring.y.set)
        targetY = static_cast<int>(std::lround(spring.y.position * (resized ? spring.height : m_screenHeight) / 2));

    if (targetX != m_relativeX || targetY != m_relativeY)
        m_context.output.moveRelative(targetX - m_relativeX, targetY - m_relativeY);
    m_relativeX = targetX;
    m_relativeY = targetY;
}

void Mouse::poll()
{
    if (deadline() > m_context.now)
        return;

    const Millis elapsed = m_context.now - m_lastTick;
    m_lastTick = m_context.now;
    m_nextTick = m_context.now + m_interval;

    for (Movement &movement : m_movements)
        movement.button->prepareAcceleration();

    moveCursor(static_cast<double>(elapsed));
    moveSprings();

    if (m_movements.empty())
        m_remainderX = m_remainderY = 0.0;
}

Millis Mouse::deadline() const
{
    if (!m_movements.empty())
        return m_nextTick;
    return (m_released[0].isSet() || m_released[1].isSet()) ? m_context.now : NEVER;
}

} // namespace amx
