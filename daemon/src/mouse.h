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

#include <cstdint>
#include <vector>

namespace amx {

class Button;
class Context;

enum MouseDirection
{
    MouseUp = 1,
    MouseDown = 2,
    MouseLeft = 3,
    MouseRight = 4
};

/**
 * @brief Combines the mouse movement of all active buttons.
 *
 * There are two kinds of movement: cursor (speed depends on the position of
 * the stick) and spring (position depends on the position of the stick).
 */
class Mouse
{
  public:
    explicit Mouse(Context &context);

    void setRefreshInterval(int milliseconds) { m_interval = milliseconds; }
    void setScreenSize(int width, int height);

    void start(Button &button, int direction);
    void stop(Button &button, int direction);

    void addSpeedModifier(double value);
    void removeSpeedModifier();

    void poll();
    std::int64_t deadline() const;

  private:
    struct Movement
    {
        Button *button;
        int direction;
        bool easing;
        std::int64_t easingStart;
    };

    /** @brief Position of one axis requested by a spring. */
    struct SpringAxis
    {
        bool set = false;
        double position = 0.0;
        /** Position used instead if there are no other active springs */
        double releasePosition = 0.0;
    };

    struct Spring
    {
        SpringAxis x;
        SpringAxis y;
        int width = 0;
        int height = 0;

        bool isSet() const { return x.set || y.set; }
    };

    double speed(Movement &movement);
    double applyCurve(Movement &movement, double distance);
    void moveCursor(double elapsed);
    void moveSprings();
    void moveAbsoluteSpring(const Spring &spring);
    void moveRelativeSpring(const Spring &spring);

    Context &m_context;
    std::vector<Movement> m_movements;
    std::int64_t m_lastTick = 0;
    std::int64_t m_nextTick = 0;
    int m_interval = 5;

    double m_remainderX = 0.0;
    double m_remainderY = 0.0;

    double m_speedModifier = 1.0;
    int m_speedModifiers = 0;

    int m_screenWidth = 1920;
    int m_screenHeight = 1080;
    /** Released springs that have not been processed yet, absolute and relative. */
    Spring m_released[2];
    int m_relativeX = 0;
    int m_relativeY = 0;
};

} // namespace amx
