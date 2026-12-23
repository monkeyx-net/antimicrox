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

#include "gptkdevice.h"
#include "keymap.h"
#include "log.h"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <linux/input-event-codes.h>

namespace amx {

namespace {

using Action = GptkBinding::Action;

/** Inputs in the order of the SDL game controller buttons */
const int BUTTONS[] = {GptkA,  GptkB,  GptkX,  GptkY,    GptkBack,     GptkGuide,    GptkStart,   GptkL3,
                       GptkR3, GptkL1, GptkR1, GptkDPad, GptkDPad + 1, GptkDPad + 2, GptkDPad + 3};
/** Buttons of the virtual controller in the order of GptkInput, L2 and R2 are axes */
const int PAD_BUTTONS[] = {PadButtonA,    PadButtonB,  PadButtonX, PadButtonY,  PadButtonL1,    -1,
                           PadButtonL3,   PadButtonR1, -1,         PadButtonR3, PadButtonStart, PadButtonBack,
                           PadButtonGuide};
const int LEFT_TRIGGER_AXIS = 4;
const int RIGHT_TRIGGER_AXIS = 5;

const double AXIS_RANGE = 32768.0;
const double SCREEN_WIDTH = 1280.0;
const double SCREEN_HEIGHT = 1024.0;

const std::size_t MAX_STATES = 16;
const std::size_t MAX_TEXT = 64;
/** Some games check their keys only once per frame */
const int KEY_HOLD_TIME = 16;
/** Half of the alphabet */
const int LETTER_JUMP = 13;

/** @brief Maps the range from the dead zone to one to the range from zero to one. */
double scaled(double value, double deadZone)
{
    if (std::abs(value) <= deadZone || deadZone >= 1.0)
        return 0.0;
    return std::copysign((std::abs(value) - deadZone) / (1.0 - deadZone), value);
}

std::vector<int> modifierKeys(int modifiers)
{
    std::vector<int> keys;
    if (modifiers & GptkShift)
        keys.push_back(KEY_LEFTSHIFT);
    if (modifiers & GptkCtrl)
        keys.push_back(KEY_LEFTCTRL);
    if (modifiers & GptkAlt)
        keys.push_back(KEY_LEFTALT);
    return keys;
}

} // namespace

GptkDevice::GptkDevice(Context &context, GptkConfig config)
    : m_context(context)
    , m_config(std::move(config))
{
    m_repeats.fill(NEVER);
    m_stack.push_back(m_config.initial);
    if (m_config.usesPad)
        m_pad = m_context.output.createPad();
    updateStates();
}

GptkDevice::~GptkDevice()
{
    for (const GptkBinding *binding : m_bindings)
    {
        if (binding && !binding->afterRelease)
            send(*binding, false);
    }
}

// --------------------------------------------------------------- input

void GptkDevice::button(int index, bool pressed)
{
    if (index >= 0 && index < static_cast<int>(std::size(BUTTONS)))
        set(BUTTONS[index], pressed);
    updatePad(); // immediately, short presses would get lost otherwise
}

void GptkDevice::axis(int index, int value)
{
    if (index == LEFT_TRIGGER_AXIS || index == RIGHT_TRIGGER_AXIS)
    {
        const bool left = index == LEFT_TRIGGER_AXIS;
        m_triggers[left ? 0 : 1] = value;
        set(left ? GptkL2 : GptkR2, value > m_config.triggerDeadZone);
    } else if (index >= 0 && index < static_cast<int>(m_sticks.size()))
        m_sticks[static_cast<std::size_t>(index)] = value;
}

void GptkDevice::flush()
{
    updateStick(1);
    updateStick(2);
    updatePad();

    double x = 0.0;
    double y = 0.0;
    const Vector move = movement();
    const bool active = move.x != 0.0 || move.y != 0.0 || absolutePosition(x, y);
    if (!active)
        m_nextMove = NEVER;
    else if (m_nextMove == NEVER)
        m_nextMove = m_context.now;
}

void GptkDevice::updateStick(int group)
{
    const std::size_t index = static_cast<std::size_t>(group - 1) * 2;
    const bool keys = m_motion[static_cast<std::size_t>(group)] == GptkMotion::Off;
    const int x = keys ? m_sticks[index] : 0;
    const int y = keys ? m_sticks[index + 1] : 0;
    const bool moved[] = {y < 0 && -y >= m_config.keyDeadZoneY, y > m_config.keyDeadZoneY,
                          x < 0 && -x >= m_config.keyDeadZoneX, x > m_config.keyDeadZoneX};

    // Release first, the opposite direction could have the same key
    for (const bool pressed : {false, true})
    {
        for (int direction = 0; direction < 4; direction++)
        {
            if (moved[direction] == pressed)
                set(GptkDPad + group * 4 + direction, pressed);
        }
    }
}

void GptkDevice::set(int input, bool pressed)
{
    bool &state = m_pressed[static_cast<std::size_t>(input)];
    if (state == pressed)
        return;
    state = pressed;
    if (pressed)
        press(input);
    else
        release(input);
}

void GptkDevice::press(int input)
{
    const GptkBinding *binding = find(input);
    m_bindings[static_cast<std::size_t>(input)] = binding;
    if (!binding)
        return;

    if (binding->state || binding->action == Action::PopState)
        changeState(*binding, input);
    else if (binding->action == Action::TypeText)
        typeText(binding->text);
    else if (binding->action >= Action::AddLetter && isTextActive())
        handleText(binding->action);
    if (binding->repeat && canRepeat(binding->action) && isTextActive())
        m_repeats[static_cast<std::size_t>(input)] = m_context.now + m_config.repeatDelay;

    if (binding->target == GptkBinding::Target::None || binding->afterRelease)
        return;
    send(*binding, true);
    if (binding->repeat)
        m_repeats[static_cast<std::size_t>(input)] = m_context.now + m_config.repeatDelay;
}

void GptkDevice::release(int input)
{
    const GptkBinding *binding = m_bindings[static_cast<std::size_t>(input)];
    m_bindings[static_cast<std::size_t>(input)] = nullptr;
    m_repeats[static_cast<std::size_t>(input)] = NEVER;

    bool used = false;
    const auto held =
        std::find_if(m_held.begin(), m_held.end(), [&](const HeldState &state) { return state.input == input; });
    if (held != m_held.end())
    {
        used = held->used;
        m_held.erase(held);
        updateStates();
    }

    if (!binding)
        return;
    if (!binding->afterRelease)
        send(*binding, false);
    else if (!used && binding->target == GptkBinding::Target::Key)
        m_context.typeKey(binding->code, modifierKeys(binding->modifiers), KEY_HOLD_TIME);
}

void GptkDevice::send(const GptkBinding &binding, bool pressed)
{
    if (binding.target == GptkBinding::Target::None)
        return;

    const std::vector<int> modifiers = modifierKeys(binding.modifiers);
    if (pressed)
    {
        for (const int key : modifiers)
            m_context.pressKey(key);
    }

    switch (binding.target)
    {
    case GptkBinding::Target::Key:
        if (pressed)
            m_context.pressKey(binding.code);
        else
            m_context.releaseKey(binding.code);
        break;
    case GptkBinding::Target::MouseButton:
        if (pressed)
            m_context.pressMouseButton(binding.code);
        else
            m_context.releaseMouseButton(binding.code);
        break;
    case GptkBinding::Target::Wheel:
        if (pressed)
            m_context.output.wheel(0, binding.code * m_wheelAmount);
        break;
    case GptkBinding::Target::Pad: // see updatePad()
    case GptkBinding::Target::None:
        break;
    }

    if (!pressed)
    {
        for (const int key : modifiers)
            m_context.releaseKey(key);
    }
}

// -------------------------------------------------------------- states

std::vector<const GptkState *> GptkDevice::activeStates() const
{
    std::vector<const GptkState *> result;
    for (auto it = m_held.rbegin(); it != m_held.rend(); ++it)
        result.push_back(it->state);
    result.insert(result.end(), m_stack.rbegin(), m_stack.rend());
    return result;
}

const GptkBinding *GptkDevice::find(int input)
{
    for (auto it = m_held.rbegin(); it != m_held.rend(); ++it)
    {
        const GptkBinding &binding = it->state->inputs[static_cast<std::size_t>(input)];
        if (binding.action != Action::Parent)
        {
            it->used = true;
            return &binding;
        }
    }
    for (auto it = m_stack.rbegin(); it != m_stack.rend(); ++it)
    {
        const GptkBinding &binding = (*it)->inputs[static_cast<std::size_t>(input)];
        if (binding.action != Action::Parent)
            return &binding;
    }
    return nullptr;
}

const GptkBinding *GptkDevice::peek(int input) const
{
    for (const GptkState *state : activeStates())
    {
        const GptkBinding &binding = state->inputs[static_cast<std::size_t>(input)];
        if (binding.action != Action::Parent)
            return &binding;
    }
    return nullptr;
}

void GptkDevice::changeState(const GptkBinding &binding, int input)
{
    switch (binding.action)
    {
    case Action::HoldState:
        m_held.push_back({input, binding.state, false});
        break;
    case Action::SetState:
        m_stack.back() = binding.state;
        break;
    case Action::PushState:
        // The button that opens the text input could be pressed twice
        if (isTextActive() && m_stack.back() == binding.state)
            return;
        if (m_stack.size() >= MAX_STATES)
        {
            logMessage(LogLevel::Warning, m_config.path + ": too many push_state without pop_state");
            return;
        }
        m_stack.push_back(binding.state);
        break;
    default:
        popState();
        return;
    }
    updateStates();
}

void GptkDevice::popState()
{
    if (m_stack.size() <= 1)
        return;
    m_stack.pop_back();
    updateStates();
}

void GptkDevice::updateStates()
{
    m_motion.fill(GptkMotion::Parent);
    m_wheelAmount = 0;
    const std::string *characters = nullptr;
    const std::vector<std::string> *words = nullptr;

    for (const GptkState *state : activeStates())
    {
        for (std::size_t i = 0; i < m_motion.size(); i++)
        {
            if (m_motion[i] == GptkMotion::Parent)
                m_motion[i] = state->motion[i];
        }
        if (m_wheelAmount == 0)
            m_wheelAmount = state->wheelAmount;
        if (!characters && !words)
        {
            if (!state->characters.empty())
            {
                characters = &m_config.characterSets.at(state->characters);
                m_autoCapitals = state->autoCapitals;
            } else if (!state->words.empty())
                words = &m_config.wordSets.at(state->words);
        }
    }

    for (GptkMotion &mode : m_motion)
    {
        if (mode == GptkMotion::Parent)
            mode = GptkMotion::Off;
    }
    m_wheelAmount = std::max(m_wheelAmount, 1);
    updateText(characters, words);
}

// --------------------------------------------------------------- mouse

GptkDevice::Vector GptkDevice::applyDeadZone(int x, int y) const
{
    const double deadZone = m_config.mouseDeadZoneX / AXIS_RANGE;
    const Vector input = {x / AXIS_RANGE, y / AXIS_RANGE};
    const double length = std::hypot(input.x, input.y);

    // The sloped dead zones grow with the distance on the other axis. gptokeyb2
    // uses the same axis instead, its files were adjusted for that.
    const double slopeX = deadZone * std::abs(m_config.classic ? input.y : input.x);
    const double slopeY = deadZone * std::abs(m_config.classic ? input.x : input.y);
    const auto radial = [&]() {
        const double factor = length > 0.0 ? scaled(length, deadZone) / length : 0.0;
        return Vector{input.x * factor, input.y * factor};
    };

    switch (m_config.deadZoneMode)
    {
    case GptkDeadZone::Classic:
    case GptkDeadZone::Axial:
        return {std::abs(input.x) > deadZone ? input.x : 0.0,
                std::abs(input.y) > m_config.mouseDeadZoneY / AXIS_RANGE ? input.y : 0.0};
    case GptkDeadZone::Radial:
        return length >= deadZone ? input : Vector();
    case GptkDeadZone::ScaledRadial:
        return radial();
    case GptkDeadZone::SlopedAxial:
        return {std::abs(input.x) > slopeX ? input.x : 0.0, std::abs(input.y) > slopeY ? input.y : 0.0};
    case GptkDeadZone::SlopedScaledAxial:
        return {scaled(input.x, slopeX), scaled(input.y, slopeY)};
    case GptkDeadZone::Hybrid: {
        const double factor = length > 0.0 ? scaled(length, deadZone) / length : 0.0;
        return {scaled(input.x * factor, slopeX * factor), scaled(input.y * factor, slopeY * factor)};
    }
    }
    return input;
}

GptkDevice::Vector GptkDevice::movement() const
{
    // All values are rounded down to whole pixels, otherwise the speed would differ from gptokeyb
    Vector result;
    const double scale =
        m_config.deadZoneMode == GptkDeadZone::Classic ? AXIS_RANGE / m_config.mouseDivisor : m_config.mouseScale;
    for (std::size_t stick = 0; stick < 2; stick++)
    {
        if (m_motion[stick + 1] != GptkMotion::Relative)
            continue;
        const Vector position = applyDeadZone(m_sticks[stick * 2], m_sticks[stick * 2 + 1]);
        result.x += std::trunc(position.x * scale);
        result.y += std::trunc(position.y * scale);
    }

    if (m_motion[0] == GptkMotion::Relative)
    {
        Vector direction = {static_cast<double>(m_pressed[GptkDPad + 3] - m_pressed[GptkDPad + 2]),
                            static_cast<double>(m_pressed[GptkDPad + 1] - m_pressed[GptkDPad])};
        const double length = std::hypot(direction.x, direction.y);
        const double step = m_config.dpadMouseStep / (m_config.dpadMouseNormalize && length > 0.0 ? length : 1.0);
        result.x += std::trunc(direction.x * step);
        result.y += std::trunc(direction.y * step);
    }

    const bool slow = std::any_of(m_bindings.begin(), m_bindings.end(), [](const GptkBinding *binding) {
        return binding && binding->action == Action::MouseSlow;
    });
    if (slow)
    {
        result.x = std::trunc(result.x * m_config.mouseSlowScale / 100.0);
        result.y = std::trunc(result.y * m_config.mouseSlowScale / 100.0);
    }
    return result;
}

bool GptkDevice::absolutePosition(double &x, double &y) const
{
    for (std::size_t stick = 0; stick < 2; stick++)
    {
        if (m_motion[stick + 1] != GptkMotion::Absolute)
            continue;
        double stickX = m_sticks[stick * 2] * static_cast<double>(m_config.absoluteStep) / 32767.0;
        double stickY = m_sticks[stick * 2 + 1] * static_cast<double>(m_config.absoluteStep) / 32767.0;
        if (m_config.absoluteRotation == 90 || m_config.absoluteRotation == 270)
        {
            std::swap(stickX, stickY);
            (m_config.absoluteRotation == 90 ? stickX : stickY) *= -1.0;
        } else if (m_config.absoluteRotation == 180)
        {
            stickX *= -1.0;
            stickY *= -1.0;
        }
        if (std::abs(stickX) <= m_config.absoluteDeadZone && std::abs(stickY) <= m_config.absoluteDeadZone)
            continue;
        x = std::clamp((m_config.absoluteCenterX + stickX) / SCREEN_WIDTH * 2.0 - 1.0, -1.0, 1.0);
        y = std::clamp((m_config.absoluteCenterY + stickY) / SCREEN_HEIGHT * 2.0 - 1.0, -1.0, 1.0);
        return true;
    }
    return false;
}

void GptkDevice::moveMouse()
{
    const Vector move = movement();
    if (move.x != 0.0 || move.y != 0.0)
        m_context.output.moveRelative(static_cast<int>(move.x), static_cast<int>(move.y));

    double x = 0.0;
    double y = 0.0;
    if (absolutePosition(x, y) && (x != m_lastX || y != m_lastY))
    {
        m_context.output.moveAbsolute(&x, &y);
        m_lastX = x;
        m_lastY = y;
    }
}

void GptkDevice::poll()
{
    if (m_pad)
        m_pad->poll(m_context.now);

    for (std::size_t i = 0; i < m_repeats.size(); i++)
    {
        if (m_repeats[i] > m_context.now)
            continue;
        const Action action = m_bindings[i]->action;
        if (canRepeat(action))
        {
            // Never faster than the letters can be typed, it would continue after the release otherwise
            if (!isTextActive())
                m_repeats[i] = NEVER;
            else if (m_context.isTyping())
                m_repeats[i] = m_context.now + 5;
            else
            {
                handleText(action);
                m_repeats[i] = m_context.now + m_config.repeatInterval;
            }
            continue;
        }
        send(*m_bindings[i], false);
        send(*m_bindings[i], true);
        m_repeats[i] = m_context.now + m_config.repeatInterval;
    }

    if (m_nextMove <= m_context.now)
    {
        moveMouse();
        // Keep the average speed even if the call was late, but do not catch up after longer delays
        m_nextMove = std::max(m_nextMove + m_config.mouseDelay, m_context.now + 1);
    }
}

Millis GptkDevice::deadline() const
{
    const Millis repeat = *std::min_element(m_repeats.begin(), m_repeats.end());
    return std::min({m_nextMove, repeat, m_pad ? m_pad->deadline(m_context.now) : NEVER});
}

// ------------------------------------------------- virtual controller

/** The state is always calculated from all inputs, so nothing can get stuck if layouts change. */
void GptkDevice::updatePad()
{
    if (!m_pad)
        return;

    PadState state;
    const auto add = [&](PadAxis axis, int value, int minimum, int maximum) {
        state.axes[axis] = std::clamp(state.axes[axis] + value, minimum, maximum);
    };

    for (int input = 0; input < GptkInputCount; input++)
    {
        const std::size_t index = static_cast<std::size_t>(input);
        const bool trigger = input == GptkL2 || input == GptkR2;
        const int position = trigger ? std::max(m_triggers[input == GptkL2 ? 0 : 1], 0) : 0;
        const GptkBinding *binding = m_bindings[index];
        if (!binding && !m_pressed[index] && position > 0)
            binding = peek(input);
        if (!binding || binding->target != GptkBinding::Target::Pad)
            continue;

        const int code = binding->code;
        if (code == GptkL2 || code == GptkR2)
        {
            // Triggers keep their position, buttons are either released or completely pressed
            const int value = trigger ? position * PAD_TRIGGER_MAX / 32767 : PAD_TRIGGER_MAX;
            add(code == GptkL2 ? PadLeftTrigger : PadRightTrigger, value, 0, PAD_TRIGGER_MAX);
        } else if (!m_pressed[index])
        {
            continue;
        } else if (code >= GptkDPad)
        {
            static const PadAxis AXES[] = {PadHatX, PadLeftX, PadRightX};
            const int group = (code - GptkDPad) / 4;
            const int direction = (code - GptkDPad) % 4; // up, down, left, right
            const int range = group == 0 ? 1 : 32767;
            const PadAxis axis = static_cast<PadAxis>(AXES[group] + (direction < 2 ? 1 : 0));
            add(axis, direction % 2 == 0 ? -range : range, -range, range);
        } else
        {
            state.buttons[static_cast<std::size_t>(PAD_BUTTONS[code])] = true;
        }
    }

    for (std::size_t stick = 0; stick < 2; stick++)
    {
        const GptkMotion motion = m_motion[stick + 1];
        if (motion != GptkMotion::LeftPadStick && motion != GptkMotion::RightPadStick)
            continue;
        const PadAxis axis = motion == GptkMotion::LeftPadStick ? PadLeftX : PadRightX;
        add(axis, m_sticks[stick * 2], -32768, 32767);
        add(static_cast<PadAxis>(axis + 1), m_sticks[stick * 2 + 1], -32768, 32767);
    }
    m_pad->send(state);
}

// ---------------------------------------------------------- text input

void GptkDevice::type(char character)
{
    bool shift = false;
    int key = charToEvdev(character, shift);
    if (key == 0)
        key = charToEvdev('?', shift);
    m_context.typeKey(key, modifierKeys(shift ? GptkShift : 0), KEY_HOLD_TIME);
}

void GptkDevice::erase(std::size_t count)
{
    for (std::size_t i = 0; i < count; i++)
        m_context.typeKey(KEY_BACKSPACE, {}, KEY_HOLD_TIME);
}

void GptkDevice::updateText(const std::string *characters, const std::vector<std::string> *words)
{
    if (characters == m_characters && words == m_words)
        return;
    if (!isTextActive())
    {
        m_text.clear();
        m_letter = 0;
        m_word = 0;
    }
    m_characters = characters;
    m_words = words;
    if (words)
        m_word %= words->size();
    if (!characters)
        return;

    // Continue with the current letter if the new set contains it
    if (m_text.empty())
    {
        m_letter = 0;
        m_text += characters->front();
        type(m_text.back());
        return;
    }
    m_letter = characters->find(m_text.back());
    if (m_letter == std::string::npos)
    {
        m_letter = 0;
        replaceLetter(0);
    }
}

void GptkDevice::replaceLetter(int step)
{
    const std::size_t size = m_characters->size();
    m_letter = (m_letter + size + static_cast<std::size_t>(step)) % size;
    if (!m_text.empty())
    {
        erase(1);
        m_text.pop_back();
    }
    m_text += (*m_characters)[m_letter];
    type(m_text.back());
}

bool GptkDevice::canRepeat(Action action) { return action >= Action::AddLetter && action <= Action::PreviousWord; }

void GptkDevice::addLetter()
{
    if (m_text.size() >= MAX_TEXT)
        return;
    if (m_autoCapitals && !m_text.empty())
    {
        const unsigned char last = static_cast<unsigned char>(m_text.back());
        const std::size_t letter = last == ' ' ? m_characters->find('A') : m_characters->find('a');
        if ((last == ' ' || std::isalpha(last)) && letter != std::string::npos)
            m_letter = letter;
    }
    m_text += (*m_characters)[m_letter];
    type(m_text.back());
}

void GptkDevice::typeText(const std::string &text)
{
    for (const char character : text)
    {
        if (isTextActive())
        {
            // It can be changed or removed like all other letters
            if (m_text.size() >= MAX_TEXT)
                return;
            m_text += character;
            if (m_characters && m_characters->find(character) != std::string::npos)
                m_letter = m_characters->find(character);
        }
        type(character);
    }
}

void GptkDevice::changeCase(bool upper)
{
    if (m_text.empty())
        return;
    const unsigned char current = static_cast<unsigned char>(m_text.back());
    const char changed = static_cast<char>(upper ? std::toupper(current) : std::tolower(current));
    const std::size_t letter = m_characters->find(changed);
    if (changed == m_text.back() || letter == std::string::npos)
        return;
    m_letter = letter;
    replaceLetter(0);
}

void GptkDevice::replaceWord(int step)
{
    m_word = (m_word + m_words->size() + static_cast<std::size_t>(step)) % m_words->size();
    erase(m_text.size());
    m_text = (*m_words)[m_word].substr(0, MAX_TEXT);
    for (const char character : m_text)
        type(character);
}

void GptkDevice::handleText(GptkBinding::Action action)
{
    if (action == Action::FinishText || action == Action::CancelText)
    {
        if (action == Action::FinishText)
            m_context.typeKey(KEY_ENTER, {}, KEY_HOLD_TIME);
        else
            erase(m_text.size());
        m_text.clear();
        popState();
        return;
    }

    if (action == Action::NextWord || action == Action::PreviousWord)
    {
        if (m_words)
            replaceWord(action == Action::NextWord ? 1 : -1);
        return;
    }
    if (!m_characters)
        return;

    const int jump = std::clamp(static_cast<int>(m_characters->size()) / 2, 1, LETTER_JUMP);
    switch (action)
    {
    case Action::AddLetter:
        addLetter();
        break;
    case Action::JumpForward:
        replaceLetter(jump);
        break;
    case Action::JumpBack:
        replaceLetter(-jump);
        break;
    case Action::RemoveLetter:
        if (m_text.size() > 1)
        {
            erase(1);
            m_text.pop_back();
            const std::size_t letter = m_characters->find(m_text.back());
            m_letter = letter == std::string::npos ? 0 : letter;
        }
        break;
    case Action::NextLetter:
        replaceLetter(1);
        break;
    case Action::PreviousLetter:
        replaceLetter(-1);
        break;
    case Action::UpperCase:
        changeCase(true);
        break;
    case Action::LowerCase:
        changeCase(false);
        break;
    case Action::ToggleCase:
        changeCase(!m_text.empty() && std::islower(static_cast<unsigned char>(m_text.back())));
        break;
    default:
        break;
    }
}

} // namespace amx
