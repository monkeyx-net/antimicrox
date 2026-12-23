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

#include "traceoutput.h"
#include "virtualpad.h"

#include <cstdio>

namespace amx {

namespace {

class TracePad : public VirtualPad
{
  public:
    void send(const PadState &state) override
    {
        static const char *BUTTONS[] = {"a", "b", "x", "y", "l1", "r1", "l3", "r3", "back", "start", "guide"};
        static const char *AXES[] = {"left x", "left y", "right x", "right y", "l2", "r2", "dpad x", "dpad y"};
        for (std::size_t i = 0; i < PadButtonCount; i++)
        {
            if (state.buttons[i] != m_state.buttons[i])
                std::printf("xbox %s %s\n", BUTTONS[i], state.buttons[i] ? "press" : "release");
        }
        for (std::size_t i = 0; i < PadAxisCount; i++)
        {
            if (state.axes[i] != m_state.axes[i])
                std::printf("xbox %s %d\n", AXES[i], state.axes[i]);
        }
        std::fflush(stdout);
        m_state = state;
    }
    void poll(Millis) override {}
    Rumble rumble(Millis) const override { return {}; }
    Millis deadline(Millis) const override { return NEVER; }
    int descriptor() const override { return -1; }
    const std::string &devicePath() const override { return m_path; }

  private:
    PadState m_state;
    std::string m_path;
};

} // namespace

void TraceOutput::key(int code, bool pressed)
{
    std::printf("key %d %s\n", code, pressed ? "press" : "release");
    std::fflush(stdout);
}

void TraceOutput::mouseButton(int button, bool pressed)
{
    std::printf("mouse button %d %s\n", button, pressed ? "press" : "release");
    std::fflush(stdout);
}

void TraceOutput::wheel(int x, int y)
{
    std::printf("wheel %d %d\n", x, y);
    std::fflush(stdout);
}

void TraceOutput::moveRelative(int x, int y)
{
    std::printf("move %d %d\n", x, y);
    std::fflush(stdout);
}

void TraceOutput::moveAbsolute(const double *x, const double *y)
{
    std::printf("position");
    for (const double *axis : {x, y})
    {
        if (axis)
            std::printf(" %.3f", *axis);
        else
            std::printf(" -");
    }
    std::printf("\n");
    std::fflush(stdout);
}

void TraceOutput::execute(const std::string &path, const std::string &arguments)
{
    std::printf("execute %s %s\n", path.c_str(), arguments.c_str());
    std::fflush(stdout);
}

std::unique_ptr<VirtualPad> TraceOutput::createPad() { return std::make_unique<TracePad>(); }

} // namespace amx
