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

#include "button.h"
#include "context.h"
#include "mapper.h"
#include "profile.h"

#include <map>
#include <memory>
#include <string>
#include <vector>

namespace amx {

using ButtonMap = std::map<int, std::unique_ptr<Button>>;

/** @brief Four or eight buttons of a real or virtual D-pad. */
class DPad
{
  public:
    DPad(Context &context, const DPadConfig &config, ButtonMap buttons);

    /** @param direction bitmask, see DPadConfig::buttons */
    void update(int direction, bool ignoreSets);
    /** @brief Changes only a part of the direction, used by virtual D-pads. */
    void updateDirection(int bit, bool pressed, bool ignoreSets);
    void poll();
    Millis deadline() const { return m_delayEnd; }
    void reset();

  private:
    void apply(bool ignoreSets);
    int activeButtons() const;

    Context &m_context;
    const DPadConfig &m_config;
    ButtonMap m_buttons;
    int m_direction = 0;
    int m_appliedDirection = 0;
    /** Bit n is set if the button with index n is pressed */
    int m_active = 0;
    Millis m_delayEnd = NEVER;
};

/** @brief Single axis with a button at each end, also used for triggers. */
class Axis
{
  public:
    Axis(const AxisConfig &config, std::unique_ptr<Button> negative, std::unique_ptr<Button> positive);

    void setThrottle(Throttle throttle) { m_throttle = throttle; }
    /** @brief Forwards one half of the axis to a D-pad instead of its button. */
    void connect(bool positive, DPad &dpad, int direction);

    void update(int value, bool ignoreSets);
    void reset();

  private:
    struct Side
    {
        std::unique_ptr<Button> button;
        DPad *dpad = nullptr;
        int direction = 0;
    };

    int throttled(int value) const;
    void send(Side &side, bool pressed, bool ignoreSets);

    const AxisConfig &m_config;
    Throttle m_throttle;
    Side m_sides[2];
    Side *m_active = nullptr;
    double m_raw = 0.0;
};

/** @brief Analog stick with up to eight directions and a modifier button. */
class Stick
{
  public:
    Stick(Context &context, const StickConfig &config, ButtonMap buttons, std::unique_ptr<Button> modifier);

    void update(int x, int y, bool ignoreSets);
    void poll();
    Millis deadline() const { return m_delayEnd; }
    void reset();

  private:
    /** Buttons for horizontal, vertical and diagonal directions, 0 if unused */
    struct Active
    {
        int horizontal = 0;
        int vertical = 0;
        int diagonal = 0;
    };

    bool isOutsideDeadZone() const;
    int calculateDirection() const;
    Active calculateButtons(int direction) const;
    Distances calculateDistances(int button) const;
    void apply(bool ignoreSets);
    /** @returns width of up, right, down and left in degrees */
    double cardinalRange() const { return (360.0 - 4 * m_config.diagonalRange) / 4; }
    double squareAdjustment() const;
    double axisDistance(bool vertical, bool interpolate) const;
    double radialDistance() const;
    double diagonalRatio() const;
    double springRatio(bool vertical) const;

    Context &m_context;
    const StickConfig &m_config;
    ButtonMap m_buttons;
    std::unique_ptr<Button> m_modifier;

    double m_x = 0.0;
    double m_y = 0.0;
    /** Position during the previous update */
    double m_previousX = 0.0;
    double m_previousY = 0.0;
    int m_direction = 0;
    Active m_active;
    Millis m_delayEnd = NEVER;
};

/**
 * @brief Maps the input of one controller according to its profile.
 *
 * Does not know where the input comes from. All indexes start with zero and
 * match the SDL joystick or game controller indexes, depending on the profile.
 */
class Device : public Mapper, private ButtonOwner
{
  public:
    /** @param guid GUID of the controller, selects the stick calibration */
    Device(Context &context, Profile profile, int startSet = 0, const std::string &guid = std::string());
    ~Device() override;

    void button(int index, bool pressed) override;
    void axis(int index, int value) override;
    void hat(int index, int direction) override;
    /** @brief Processes stick movements, called after both axes are up to date. */
    void flush() override;

    /** @brief Announces the resting position, used to detect triggers of unknown joysticks. */
    void setInitialAxis(int index, int value) override;

    void poll() override;
    Millis deadline() const override;

    const std::string &path() const override { return m_profile.path; }
    int currentSet() const override { return m_current; }

    /** @returns path of the profile that has to replace the current one or an empty string */
    std::string takeProfileRequest() override;

  private:
    struct Set
    {
        ButtonMap buttons;
        std::map<int, std::unique_ptr<Axis>> axes;
        std::map<int, std::unique_ptr<Stick>> sticks;
        std::map<int, std::unique_ptr<DPad>> dpads;
        std::map<int, std::unique_ptr<DPad>> vdpads;
        /** All buttons, corresponding buttons have the same position in every set */
        std::vector<Button *> all;
    };

    struct DPadLink
    {
        int dpad;
        int direction;
    };

    void requestSet(int index) override { m_requestedSet = index; }
    void requestProfile(const std::string &path) override { m_requestedProfile = path; }

    void completeProfile();
    void createSet(int index);
    std::unique_ptr<Button> createButton(const ButtonConfig &config, bool analog, Set &set);
    std::unique_ptr<DPad> createDPad(const DPadConfig &config, Set &set);

    void updateButton(Set &set, int index, bool pressed, bool ignoreSets);
    void updateStick(Set &set, int index, bool ignoreSets);
    void replay(Set &set);
    void changeSet(int index);
    void applyRequests();

    Context &m_context;
    Profile m_profile;
    Set m_sets[NUMBER_OF_SETS];
    int m_current = 0;
    int m_requestedSet = -1;
    std::string m_requestedProfile;

    std::map<int, bool> m_buttons;
    std::map<int, int> m_axes;
    std::map<int, int> m_hats;
    std::map<int, int> m_stickByAxis;
    std::map<int, bool> m_movedSticks;
    std::map<int, std::vector<DPadLink>> m_dpadByButton;
    std::map<int, StickCalibration> m_calibrations;
};

} // namespace amx
