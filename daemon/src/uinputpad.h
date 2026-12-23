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

#include "virtualpad.h"

namespace amx {

/** @brief Virtual Xbox 360 controller provided by the uinput module of the kernel. */
class UInputPad : public VirtualPad
{
  public:
    /** @throws std::runtime_error if the device could not be created */
    UInputPad();
    ~UInputPad() override;

    UInputPad(const UInputPad &) = delete;
    UInputPad &operator=(const UInputPad &) = delete;

    void send(const PadState &state) override;
    void poll(Millis now) override;
    Rumble rumble(Millis now) const override { return m_mixer.level(now); }
    Millis deadline(Millis now) const override { return m_mixer.deadline(now); }
    int descriptor() const override { return m_device; }
    const std::string &devicePath() const override { return m_path; }

  private:
    void create();
    void upload(int request);
    void erase(int request);

    int m_device = -1;
    std::string m_path;
    PadState m_state;
    RumbleMixer m_mixer;
};

} // namespace amx
