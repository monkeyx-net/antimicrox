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
#include "gptkconfig.h"
#include "mapper.h"

#include <array>
#include <memory>
#include <string>
#include <vector>

namespace amx {

/**
 * @brief Maps a game controller according to a gptokeyb configuration.
 *
 * Layouts ("states") are stacked. Every input is looked up from top to bottom
 * until a layout has a binding for it. Layouts which are active only while a
 * button is held are always on top.
 */
class GptkDevice : public Mapper
{
  public:
    GptkDevice(Context &context, GptkConfig config);
    ~GptkDevice() override;

    void button(int index, bool pressed) override;
    void axis(int index, int value) override;
    void hat(int, int) override {}
    void flush() override;
    void setInitialAxis(int, int) override {}

    void poll() override;
    Millis deadline() const override;

    const std::string &path() const override { return m_config.path; }
    int currentSet() const override { return 0; }
    std::string takeProfileRequest() override { return std::string(); }
    const VirtualPad *pad() const override { return m_pad.get(); }

  private:
    struct HeldState
    {
        int input;
        const GptkState *state;
        /** True if another input used a binding of this state */
        bool used;
    };

    struct Vector
    {
        double x = 0.0;
        double y = 0.0;
    };

    void set(int input, bool pressed);
    void press(int input);
    void release(int input);
    void send(const GptkBinding &binding, bool pressed);
    const GptkBinding *find(int input);
    void changeState(const GptkBinding &binding, int input);
    void popState();
    /** @brief Updates everything that depends on the active states. */
    void updateStates();
    std::vector<const GptkState *> activeStates() const;

    void updateStick(int group);
    void updatePad();
    /** @returns binding that would be used if the input was pressed now */
    const GptkBinding *peek(int input) const;
    Vector applyDeadZone(int x, int y) const;
    Vector movement() const;
    /** @returns true if a stick requests a position of the mouse */
    bool absolutePosition(double &x, double &y) const;
    void moveMouse();

    bool isTextActive() const { return m_characters || m_words; }
    void updateText(const std::string *characters, const std::vector<std::string> *words);
    void handleText(GptkBinding::Action action);
    void replaceLetter(int step);
    void changeCase(bool upper);
    void replaceWord(int step);
    void type(char character);
    void typeText(const std::string &text);
    void addLetter();
    static bool canRepeat(GptkBinding::Action action);
    void erase(std::size_t count);

    Context &m_context;
    const GptkConfig m_config;

    std::vector<const GptkState *> m_stack;
    std::vector<HeldState> m_held;
    std::array<bool, GptkInputCount> m_pressed = {};
    /** Bindings which were selected when the inputs were pressed */
    std::array<const GptkBinding *, GptkInputCount> m_bindings = {};
    std::array<Millis, GptkInputCount> m_repeats;

    std::array<int, 4> m_sticks = {};
    /** Position of L2 and R2 */
    std::array<int, 2> m_triggers = {};
    std::array<GptkMotion, 3> m_motion;
    std::unique_ptr<VirtualPad> m_pad;
    int m_wheelAmount = 1;
    Millis m_nextMove = NEVER;
    double m_lastX = 0.0;
    double m_lastY = 0.0;

    const std::string *m_characters = nullptr;
    const std::vector<std::string> *m_words = nullptr;
    bool m_autoCapitals = false;
    std::string m_text;
    std::size_t m_letter = 0;
    std::size_t m_word = 0;
};

} // namespace amx
