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

#include "context.h"
#include "profile.h"

#include <vector>

namespace amx {

/** @brief Receives requests of buttons that affect the whole device. */
class ButtonOwner
{
  public:
    virtual ~ButtonOwner() = default;
    virtual void requestSet(int index) = 0;
    virtual void requestProfile(const std::string &path) = 0;
};

/** @brief Position of the stick or axis which a button belongs to, from 0.0 to 1.0. */
struct Distances
{
    /** Used to select a distance zone */
    double zone = 1.0;
    /** Used for speed and position of the mouse */
    double mouse = 1.0;
    /** Used to detect fast movements, signed for axes */
    double raw = 1.0;
    double previousRaw = 0.0;
    /** Ratio used for the spring release radius */
    double springX = 1.0;
    double springY = 1.0;
};

/**
 * @brief Runs the actions assigned to a button.
 *
 * Actions are executed in order until one of them has to wait, for example a
 * pause. poll() continues the sequence. If the button is released while keys
 * have to be pressed for a minimal time then the release is postponed.
 */
class Button
{
  public:
    /** @param analog true for buttons of sticks and axes, false for buttons with only two states */
    Button(Context &context, ButtonOwner &owner, const ButtonConfig &config, bool analog, int keyPressTime);
    ~Button();

    Button(const Button &) = delete;
    Button &operator=(const Button &) = delete;

    /**
     * @brief Updates the state of the physical button.
     * Has to be called for every movement of analog buttons, even if the state did not change.
     * @param ignoreSets Do not perform set changes which are connected to the button
     */
    void event(bool pressed, bool ignoreSets = false);
    void setDistances(const Distances &distances);

    void poll();
    Millis deadline() const;

    /** @brief Releases everything immediately and forgets the current state. */
    void reset();

    bool isDown() const { return m_down; }
    bool isWhileHeld() const { return m_whileHeld; }
    /** @brief Marks a button that has to return to the previous set after release. */
    void setWhileHeld() { m_whileHeld = true; }

    const ButtonConfig &config() const { return m_config; }
    double mouseDistance() const;
    double springReleaseDistance(bool vertical) const;

    /** @brief Has to be called before each update of the mouse. */
    void prepareAcceleration();
    /** @returns speed multiplied by the additional acceleration */
    double applyAcceleration(double speed);

  private:
    struct Wheel
    {
        int button;
        Millis lastEvent;
    };

    /** State of the additional acceleration that is caused by fast movements */
    struct Acceleration
    {
        double last = 0.0;
        double current = 0.0;
        double start = 0.0;
        double multiplier = 0.0;
        double previousMultiplier = 0.0;
        double travel = 0.0;
        Millis startTime = 0;
        bool updateLast = false;
        bool updateStart = false;
        double nextPreviousMultiplier = 0.0;
    };

    void press(bool ignoreSets);
    void release(bool ignoreSets);
    void finishRelease();
    void changeSetAfterRelease();
    void startReleaseActions();
    void rewind();

    void run();
    void advance();
    void continueSequence();
    void skipActions();
    void stopTimers();
    bool isWaiting() const { return m_keyPressActive || m_pause >= 0 || m_hold >= 0; }
    int keyPressTime() const;
    int segmentStart() const { return m_previousCycle + 1; }

    int findDistanceZone() const;
    void updateDistanceZone();

    void activate(const Slot &slot);
    void deactivate(const Slot &slot);
    void releaseActive();

    void startTurbo();
    void toggleTurbo();
    Millis turboDeadline() const;
    void scroll(int button);
    int wheelInterval(int button) const;
    void updateAccelerationDistances();
    double accelerationMultiplier(double travel, double &progress) const;

    Context &m_context;
    ButtonOwner &m_owner;
    const ButtonConfig &m_config;
    const bool m_analog;
    const int m_defaultKeyPressTime;

    bool m_down = false;    // physical state
    bool m_pressed = false; // state after processing of the toggle option
    bool m_toggled = false;
    bool m_whileHeld = false;
    bool m_waitsForSet = false; // set change requested, actions are not executed
    bool m_ignoreSets = false;

    int m_position = 0;
    int m_previousCycle = -1;
    int m_cycle = -1;
    int m_distance = -1;
    int m_pause = -1;
    int m_hold = -1;
    int m_delay = -1;
    int m_release = -1;
    int m_keyPress = -1;
    bool m_keyPressActive = false;

    Millis m_pressTime = NEVER;
    Millis m_holdStart = 0;
    Millis m_heldStart = 0;
    Millis m_pauseStart = 0;
    Millis m_delayStart = 0;
    Millis m_keyPressStart = 0;

    bool m_turboActive = false;
    bool m_turboDown = false;
    Millis m_turboStart = 0;

    std::vector<const Slot *> m_active;
    std::vector<Wheel> m_wheels;

    Distances m_distances;
    double m_lastMouseDistance = 1.0;
    Acceleration m_acceleration;
};

} // namespace amx
