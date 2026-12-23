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

#include "gptkconfig.h"
#include "keymap.h"

#include <algorithm>
#include <cctype>
#include <cstdlib>
#include <fstream>
#include <iterator>
#include <linux/input-event-codes.h>
#include <stdexcept>

namespace amx {

namespace {

using Action = GptkBinding::Action;
using Target = GptkBinding::Target;

const char MAIN_STATE[] = "controls";
const char HOTKEY_STATE[] = "hk_hotkey";
/** The virtual controller has the same names as the real one, not available in gptokeyb */
const char PAD_PREFIX[] = "xbox_";
const char WHITESPACE[] = " \t\r\n\v\f";

const std::map<std::string, int> INPUTS = {{"a", GptkA},
                                           {"b", GptkB},
                                           {"x", GptkX},
                                           {"y", GptkY},
                                           {"l1", GptkL1},
                                           {"l2", GptkL2},
                                           {"l3", GptkL3},
                                           {"r1", GptkR1},
                                           {"r2", GptkR2},
                                           {"r3", GptkR3},
                                           {"start", GptkStart},
                                           {"back", GptkBack},
                                           {"select", GptkBack},
                                           {"guide", GptkGuide},
                                           {"up", GptkDPad},
                                           {"down", GptkDPad + 1},
                                           {"left", GptkDPad + 2},
                                           {"right", GptkDPad + 3},
                                           {"left_analog_up", GptkLeftStick},
                                           {"left_analog_down", GptkLeftStick + 1},
                                           {"left_analog_left", GptkLeftStick + 2},
                                           {"left_analog_right", GptkLeftStick + 3},
                                           {"right_analog_up", GptkRightStick},
                                           {"right_analog_down", GptkRightStick + 1},
                                           {"right_analog_left", GptkRightStick + 2},
                                           {"right_analog_right", GptkRightStick + 3}};

const std::map<std::string, int> GROUPS = {
    {"dpad", GptkDPad}, {"left_analog", GptkLeftStick}, {"right_analog", GptkRightStick}};

const std::map<std::string, int> KEYS = {{"up", KEY_UP},
                                         {"down", KEY_DOWN},
                                         {"left", KEY_LEFT},
                                         {"right", KEY_RIGHT},
                                         {"space", KEY_SPACE},
                                         {"esc", KEY_ESC},
                                         {"end", KEY_END},
                                         {"home", KEY_HOME},
                                         {"shift", KEY_LEFTSHIFT},
                                         {"leftshift", KEY_LEFTSHIFT},
                                         {"left_shift", KEY_LEFTSHIFT},
                                         {"rightshift", KEY_RIGHTSHIFT},
                                         {"right_shift", KEY_RIGHTSHIFT},
                                         {"ctrl", KEY_LEFTCTRL},
                                         {"leftctrl", KEY_LEFTCTRL},
                                         {"left_ctrl", KEY_LEFTCTRL},
                                         {"rightctrl", KEY_RIGHTCTRL},
                                         {"right_ctrl", KEY_RIGHTCTRL},
                                         {"alt", KEY_LEFTALT},
                                         {"leftalt", KEY_LEFTALT},
                                         {"left_alt", KEY_LEFTALT},
                                         {"rightalt", KEY_RIGHTALT},
                                         {"right_alt", KEY_RIGHTALT},
                                         {"backspace", KEY_BACKSPACE},
                                         {"enter", KEY_ENTER},
                                         {"pageup", KEY_PAGEUP},
                                         {"page_up", KEY_PAGEUP},
                                         {"pagedown", KEY_PAGEDOWN},
                                         {"page_down", KEY_PAGEDOWN},
                                         {"insert", KEY_INSERT},
                                         {"delete", KEY_DELETE},
                                         {"capslock", KEY_CAPSLOCK},
                                         {"tab", KEY_TAB},
                                         {"pause", KEY_PAUSE},
                                         {"menu", KEY_MENU},
                                         {"numpad0", KEY_KP0},
                                         {"numpad1", KEY_KP1},
                                         {"numpad2", KEY_KP2},
                                         {"numpad3", KEY_KP3},
                                         {"numpad4", KEY_KP4},
                                         {"numpad5", KEY_KP5},
                                         {"numpad6", KEY_KP6},
                                         {"numpad7", KEY_KP7},
                                         {"numpad8", KEY_KP8},
                                         {"numpad9", KEY_KP9},
                                         {"numpad*", KEY_KPASTERISK},
                                         {"numpad/", KEY_KPSLASH},
                                         {"numpad+", KEY_KPPLUS},
                                         {"numpad-", KEY_KPMINUS},
                                         {"numpad,", KEY_KPCOMMA},
                                         {"numpad.", KEY_KPDOT},
                                         {"numpadenter", KEY_KPENTER},
                                         {"f1", KEY_F1},
                                         {"f2", KEY_F2},
                                         {"f3", KEY_F3},
                                         {"f4", KEY_F4},
                                         {"f5", KEY_F5},
                                         {"f6", KEY_F6},
                                         {"f7", KEY_F7},
                                         {"f8", KEY_F8},
                                         {"f9", KEY_F9},
                                         {"f10", KEY_F10},
                                         {"f11", KEY_F11},
                                         {"f12", KEY_F12}};

const std::map<std::string, int> MOUSE_BUTTONS = {
    {"mouse_left", 1}, {"mouse_middle", 2}, {"mouse_right", 3}, {"mouse_back", 8}, {"mouse_forward", 9}};

const std::map<std::string, Action> ACTIONS = {
    {"mouse_slow", Action::MouseSlow},       {"pop_state", Action::PopState},       {"hold_state", Action::HoldState},
    {"push_state", Action::PushState},       {"set_state", Action::SetState},       {"add_letter", Action::AddLetter},
    {"remove_letter", Action::RemoveLetter}, {"next_letter", Action::NextLetter},   {"prev_letter", Action::PreviousLetter},
    {"next_word", Action::NextWord},         {"prev_word", Action::PreviousWord},   {"upper_case", Action::UpperCase},
    {"lower_case", Action::LowerCase},       {"toggle_case", Action::ToggleCase},   {"finish_text", Action::FinishText},
    {"cancel_text", Action::CancelText},     {"jump_forward", Action::JumpForward}, {"jump_back", Action::JumpBack},
    {"type_text", Action::TypeText}};

const std::map<std::string, GptkDeadZone> DEAD_ZONES = {{"axial", GptkDeadZone::Axial},
                                                        {"radial", GptkDeadZone::Radial},
                                                        {"scaled_radial", GptkDeadZone::ScaledRadial},
                                                        {"sloped_axial", GptkDeadZone::SlopedAxial},
                                                        {"sloped_scaled_axial", GptkDeadZone::SlopedScaledAxial},
                                                        {"hybrid", GptkDeadZone::Hybrid}};

/** Keys of the first gptokeyb which are used unless the file changes them */
const char CLASSIC_DEFAULTS[] = "back=esc\nstart=enter\nguide=enter\n"
                                "a=x\nb=z\nx=c\ny=a\nl1=rightshift\nl2=home\nl3=mouse_left\n"
                                "r1=leftshift\nr2=end\nr3=mouse_right\n"
                                "up=up\ndown=down\nleft=left\nright=right\n"
                                "left_analog_up=w\nleft_analog_down=s\nleft_analog_left=a\nleft_analog_right=d\n"
                                "right_analog_up=end\nright_analog_down=home\n"
                                "right_analog_left=left\nright_analog_right=right\n"
                                "a_hk=enter\nb_hk=esc\nx_hk=c\ny_hk=a\nl1_hk=esc\nl2_hk=home\nr1_hk=enter\nr2_hk=end\n";

const char TEXT_HOTKEY_STATE[] = "hk_start";
const char TEXT_STATE[] = "text_input";
const char TEXT_LAYOUT[] = "up=prev_letter repeat\ndown=next_letter repeat\nleft=remove_letter repeat\nright=add_letter\n"
                           "a=finish_text\nb=remove_letter repeat\nx=toggle_case\ny=type_text \" \"\n"
                           "l1=jump_back repeat\nr1=jump_forward repeat\nstart=finish_text\nback=cancel_text\n";

struct Entry
{
    std::string section;
    std::string name;
    std::string value;
};

std::string lower(std::string text)
{
    std::transform(text.begin(), text.end(), text.begin(), [](unsigned char c) { return std::tolower(c); });
    return text;
}

std::string trim(const std::string &text)
{
    const std::size_t begin = text.find_first_not_of(WHITESPACE);
    if (begin == std::string::npos)
        return "";
    return text.substr(begin, text.find_last_not_of(WHITESPACE) - begin + 1);
}

bool startsWith(const std::string &text, const std::string &prefix) { return text.compare(0, prefix.size(), prefix) == 0; }

bool endsWith(const std::string &text, const std::string &suffix)
{
    return text.size() > suffix.size() && text.compare(text.size() - suffix.size(), suffix.size(), suffix) == 0;
}

/** @brief Comments start with a separated # or ; */
std::string removeComment(const std::string &text)
{
    for (std::size_t i = 1; i < text.size(); i++)
    {
        if ((text[i] == '#' || text[i] == ';') && std::isspace(static_cast<unsigned char>(text[i - 1])))
            return text.substr(0, i);
    }
    return text;
}

std::vector<Entry> parseLines(const std::string &content)
{
    std::vector<Entry> result;
    std::string section;
    std::size_t position = 0;
    while (position < content.size())
    {
        const std::size_t end = std::min(content.find('\n', position), content.size());
        const std::string original = content.substr(position, end - position);
        const std::string line = trim(original);
        position = end + 1;

        if (line.empty() || line[0] == '#' || line[0] == ';')
            continue;
        if (line[0] == '[' && line.find(']') != std::string::npos)
        {
            section = lower(trim(line.substr(1, line.find(']') - 1)));
            continue;
        }

        const std::size_t separator = line.find_first_of("=:");
        if (separator != std::string::npos)
            result.push_back({section, lower(trim(line.substr(0, separator))), line.substr(separator + 1)});
        else if (std::isspace(static_cast<unsigned char>(original[0])) && !result.empty())
            result.push_back({section, result.back().name, " " + line}); // continues the previous line
        else
            result.push_back({section, line, ""});
    }
    return result;
}

/** @brief Splits by whitespace, quotes at the begin of a word keep it together. */
std::vector<std::string> split(const std::string &text)
{
    std::vector<std::string> result;
    std::size_t i = 0;
    while ((i = text.find_first_not_of(WHITESPACE, i)) != std::string::npos)
    {
        const bool quoted = text[i] == '"' || text[i] == '\'';
        const std::size_t begin = quoted ? i + 1 : i;
        const std::size_t end =
            std::min(quoted ? text.find(text[i], begin) : text.find_first_of(WHITESPACE, begin), text.size());
        if (end > begin)
            result.push_back(text.substr(begin, end - begin));
        i = quoted ? end + 1 : end;
        if (i >= text.size())
            break;
    }
    return result;
}

std::string stateKey(const std::string &name)
{
    const std::string key = lower(name);
    return startsWith(key, "controls:") ? key.substr(9) : key;
}

/** @returns 0 for the D-pad, 1 for the left stick, 2 for the right stick, -1 for buttons */
int motionGroup(int input) { return input < GptkDPad ? -1 : (input - GptkDPad) / 4; }

int parseNumber(const std::string &text, int minimum, int maximum, int fallback)
{
    char *end = nullptr;
    const long value = std::strtol(text.c_str(), &end, 10);
    if (end == text.c_str() || *end != '\0')
        return fallback;
    return static_cast<int>(std::clamp<long>(value, minimum, maximum));
}

std::string readFile(const std::string &path)
{
    std::ifstream file(path, std::ios::binary);
    if (!file)
        throw std::runtime_error("Could not open " + path);
    std::string content((std::istreambuf_iterator<char>(file)), std::istreambuf_iterator<char>());
    if (startsWith(content, "\xEF\xBB\xBF"))
        content.erase(0, 3);
    return content;
}

bool isTrue(const std::string &value)
{
    const std::string text = lower(value);
    return text == "y" || text == "yes" || text == "true" || text == "on" || text == "1";
}

class Parser
{
  public:
    Parser(const std::string &path, const GptkEnvironment &environment)
        : m_game(lower(environment.game))
    {
        m_config.path = path;
        const bool isFile = path != XBOX_PROFILE;
        const std::string content = isFile ? readFile(path) : "[controls]\noverlay = xbox\n";

        m_config.characterSets = {
            {"basic", "ABCDEFGHIJKLMNOPQRSTUVWXYZ .,-_() 0123456789 "},
            {"extended", "ABCDEFGHIJKLMNOPQRSTUVWXYZ abcdefghijklmnopqrstuvwxyz .,-_() 0123456789 "},
            {"full", "ABCDEFGHIJKLMNOPQRSTUVWXYZ abcdefghijklmnopqrstuvwxyz .,-_()@#%&*-+!\"':;/?~`|{}$^=[]\\<> 0123456789"},
            {"digits", "0123456789"},
            {"hex", "0123456789ABCDEF"},
            {"alpha", "ABCDEFGHIJKLMNOPQRSTUVWXYZ"}};

        const std::vector<Entry> entries = parseLines(content);
        m_config.classic = std::none_of(entries.begin(), entries.end(), isNewFeature);
        mainState().wheelAmount = 1;

        readHotkey();
        if (m_config.classic)
            readClassic(entries);
        else
            readSections(entries);
        if (!m_used)
            throw std::runtime_error(path + " is neither an AntiMicroX profile nor a gptokeyb configuration");
        // The first gptokeyb has no global file and uses other units for the same options
        if (isFile && !m_config.classic && !environment.globalFile.empty())
            readGlobalFile(environment.globalFile);
        if (environment.textInput || !environment.textPreset.empty())
            addTextInput(environment);
        connectStates();
    }

    GptkConfig take() { return std::move(m_config); }

  private:
    static bool isNewFeature(const Entry &entry)
    {
        return !entry.section.empty() || GROUPS.count(entry.name) > 0 || entry.name == "hotkey" || entry.name == "overlay" ||
               entry.name == "charset" || entry.name == "wordset" || entry.name == "controls" ||
               entry.name == "repeat_rate" || entry.name == "mouse_wheel_amount" || entry.name == "dpad_mouse_normalize" ||
               startsWith(entry.name, "absolute_") || startsWith(lower(trim(entry.value)), PAD_PREFIX) ||
               startsWith(lower(trim(entry.value)), "type_text");
    }

    GptkState &mainState() { return m_config.states[MAIN_STATE]; }

    void warn(const std::string &text)
    {
        const std::string message = m_source.empty() ? text : m_source + ": " + text;
        if (std::find(m_config.warnings.begin(), m_config.warnings.end(), message) == m_config.warnings.end())
            m_config.warnings.push_back(message);
    }

    void readHotkey()
    {
        const char *name = std::getenv("HOTKEY");
        const auto input = INPUTS.find(name ? lower(name) : "");
        if (input != INPUTS.end())
            m_hotkeys = {input->second};
        else if (m_config.classic)
            m_hotkeys = {GptkBack, GptkGuide};
        else
            m_hotkeys = {GptkBack};
    }

    // ------------------------------------------------------ first gptokeyb

    void readClassic(const std::vector<Entry> &entries)
    {

        m_config.deadZoneMode = GptkDeadZone::Classic;
        m_config.dpadMouseNormalize = false;
        m_config.mouseDeadZoneX = m_config.mouseDeadZoneY = 15000;
        m_config.keyDeadZoneX = m_config.keyDeadZoneY = 15000;
        overlay(m_config.states[HOTKEY_STATE], "parent");

        for (const Entry &entry : parseLines(CLASSIC_DEFAULTS))
            readClassicEntry(entry.name, entry.value);
        m_used = false;

        int deadZone = 15000;
        for (const Entry &entry : entries)
        {
            // There are no quotes and everything after the first word is ignored
            const std::string value = trim(entry.value);
            const std::string word = value.substr(0, value.find_first_of(WHITESPACE));
            if (entry.name == "deadzone")
            {
                deadZone = parseNumber(word, 0, 32767, 15000);
                m_used = true;
            } else
            {
                readClassicEntry(entry.name, word);
            }
        }
        // The other two values only affect the classic calculation for the mouse
        m_config.keyDeadZoneX = m_config.keyDeadZoneY = deadZone;
        if (m_config.deadZoneMode != GptkDeadZone::Classic)
            m_config.mouseDeadZoneX = m_config.mouseDeadZoneY = deadZone;

        if (mainState().motion[0] == GptkMotion::Relative)
        {
            for (int input = GptkDPad; input < GptkLeftStick; input++)
                clearKey(mainState().inputs[static_cast<std::size_t>(input)]);
        }

        for (const int input : m_hotkeys)
        {
            GptkBinding &binding = mainState().inputs[static_cast<std::size_t>(input)];
            binding.action = Action::HoldState;
            binding.stateName = HOTKEY_STATE;
            binding.afterRelease = true;
            binding.repeat = false;
        }
    }

    void readClassicEntry(const std::string &name, const std::string &value)
    {
        const bool hotkey = endsWith(name, "_hk");
        const auto input = INPUTS.find(hotkey ? name.substr(0, name.size() - 3) : name);
        if (input == INPUTS.end())
        {
            readClassicOption(name, value);
            return;
        }
        m_used = true;

        GptkState &state = hotkey ? m_config.states[HOTKEY_STATE] : mainState();
        GptkBinding &binding = state.inputs[static_cast<std::size_t>(input->second)];
        const std::string word = lower(value);
        const int group = motionGroup(input->second);
        if (word == "repeat")
        {
            binding.repeat = !hotkey;
        } else if (startsWith(word, "mouse_movement_") && group >= 0)
        {
            state.motion[static_cast<std::size_t>(group)] = GptkMotion::Relative;
            clearKey(binding);
        } else if (word == "mouse_slow" && !hotkey)
        {
            clearKey(binding);
            binding.action = Action::MouseSlow;
        } else if (!addModifier(binding, word, false))
        {
            // Unknown keys remove the default
            clearKey(binding);
            if (!setKey(binding, word) && !word.empty() && word != "\\\"")
                warnKey(name, word);
        }
    }

    void readClassicOption(const std::string &name, const std::string &value)
    {
        static const int BIG = 100000;
        m_used = true;
        if (name == "deadzone_mode")
            readDeadZoneMode(value);
        else if (name == "deadzone_x")
            m_config.mouseDeadZoneX = parseNumber(value, 0, 32767, 15000);
        else if (name == "deadzone_y")
            m_config.mouseDeadZoneY = parseNumber(value, 0, 32767, 15000);
        else if (name == "deadzone_triggers")
            m_config.triggerDeadZone = parseNumber(value, 0, 32767, 3000);
        else if (name == "deadzone_scale")
            m_config.mouseScale = parseNumber(value, 0, 32768, 512);
        else if (name == "mouse_scale")
            m_config.mouseDivisor = parseNumber(value, 1, BIG, 512);
        else if (name == "mouse_delay" || name == "deadzone_delay")
            m_config.mouseDelay = parseNumber(value, 1, 3000, 16);
        else if (name == "mouse_slow_scale")
            m_config.mouseSlowScale = parseNumber(value, 1, 100, 50);
        else if (name == "dpad_mouse_step")
            m_config.dpadMouseStep = parseNumber(value, 0, 1000, 5);
        else if (name == "repeat_delay")
            m_config.repeatDelay = parseNumber(value, 1, BIG, 500);
        else if (name == "repeat_interval")
            m_config.repeatInterval = parseNumber(value, 1, BIG, 60);
        else
        {
            m_used = false;
            warn("Unknown entry \"" + name + "\"");
        }
    }

    // ---------------------------------------------------------- gptokeyb2

    void readSections(const std::vector<Entry> &entries)
    {
        std::vector<Entry> hotkeyEntries;
        const bool hasControls = readSectionEntries(entries, hotkeyEntries);
        if (hasControls || hotkeyEntries.empty())
            return;
        readStateEntry(mainState(), "hotkey", {"hold_state", HOTKEY_STATE}, false);
        GptkState &state = m_config.states[HOTKEY_STATE];
        overlay(state, "parent");
        for (const Entry &entry : hotkeyEntries)
            readStateEntry(state, entry.name.substr(0, entry.name.size() - 3), split(removeComment(entry.value)), false);
    }

    void readGlobalFile(const std::string &path)
    {
        m_source = path;
        std::vector<Entry> entries = parseLines(readFile(path));
        for (Entry &entry : entries)
        {
            if (entry.section.empty())
                entry.section = "config";
        }
        std::vector<Entry> hotkeyEntries;
        readSectionEntries(entries, hotkeyEntries);
        m_source.clear();
    }

    /** @returns true if there was at least one section with controls */
    bool readSectionEntries(const std::vector<Entry> &entries, std::vector<Entry> &hotkeyEntries)
    {
        bool hasControls = false;
        for (const Entry &entry : entries)
        {
            const std::vector<std::string> words = split(removeComment(entry.value));
            const bool controls = entry.section == MAIN_STATE || startsWith(entry.section, "controls:");
            if (controls)
            {
                hasControls = true;
                // Sections without any usable entry can be the target of other states as well
                m_config.states[stateKey(entry.section)];
            }
            const bool gameSection = startsWith(entry.section, "config:");
            if (gameSection && trim(entry.section.substr(7)) != m_game)
            {
                if (m_game.empty())
                    warn("Sections for single games are not used without --game or --quit-program");
                continue;
            }
            if (!controls && !gameSection && !entry.section.empty() && entry.section != "config")
            {
                warn("Section [" + entry.section + "] is not used");
                continue;
            }
            if (words.empty())
                continue;

            if (entry.section == "config" || gameSection)
                readOption(entry.name, words);
            else if (entry.section.empty() && endsWith(entry.name, "_hk"))
                hotkeyEntries.push_back(entry);
            else
                readStateEntry(m_config.states[controls ? stateKey(entry.section) : MAIN_STATE], entry.name, words,
                               !controls);
        }
        return hasControls;
    }

    /** @param options true if the section can contain options as well */
    void readStateEntry(GptkState &state, const std::string &name, const std::vector<std::string> &words, bool options)
    {
        const std::string value = lower(words[0]);
        const auto input = INPUTS.find(name);
        const auto group = GROUPS.find(name);
        const bool used = m_used;
        m_used = true;
        if (name == "hotkey")
            bind(state, m_hotkeys.front(), 1, name, words, options);
        else if (input != INPUTS.end())
            bind(state, input->second, 1, name, words, options);
        else if (group != GROUPS.end())
            bind(state, group->second, 4, name, words, options);
        else if (name == "overlay")
            overlay(state, words[0]);
        else if (name == "mouse_wheel_amount")
            state.wheelAmount = value == "parent" ? 0 : parseNumber(value, 1, 32, 1);
        else if (name == "charset" && !options)
        {
            const bool known = m_config.characterSets.count(value) > 0;
            if (!known)
                warn("Unknown charset \"" + words[0] + "\"");
            state.characters = known ? value : "basic";
            state.words.clear();
        } else if (name == "wordset" && !options)
        {
            if (m_config.wordSets.count(value) == 0)
            {
                warn("Unknown wordset \"" + words[0] + "\"");
                return;
            }
            state.words = value;
            state.characters.clear();
        } else if (name == "auto_capitals" && !options)
        {
            state.autoCapitals = isTrue(value);
        } else if (name == "exclusive")
        {
            if (value == "true")
                warn("\"exclusive\" is not used, start antimicroxd with --grab instead");
        } else if (options || startsWith(name, "absolute_"))
        {
            m_used = used;
            readOption(name, words);
        } else
        {
            m_used = used;
            warn("Unknown entry \"" + name + "\"");
        }
    }

    void readOption(const std::string &name, const std::vector<std::string> &words)
    {
        const std::string value = lower(words[0]);
        const bool used = m_used;
        m_used = true;
        if (name == "repeat_delay")
            m_config.repeatDelay = parseNumber(value, 16, 3000, 500);
        else if (name == "repeat_rate")
            m_config.repeatInterval = parseNumber(value, 16, 3000, 60);
        else if (name == "mouse_slow_scale")
            m_config.mouseSlowScale = parseNumber(value, 1, 100, 50);
        else if (name == "deadzone_mode")
            readDeadZoneMode(value);
        else if (name == "deadzone_scale" || name == "mouse_scale")
            m_config.mouseScale = parseNumber(value, 1, 32768, 512);
        else if (name == "deadzone")
            setDeadZones(parseNumber(value, 500, 32768, 15000), true, true);
        else if (name == "deadzone_x")
            setDeadZones(parseNumber(value, 500, 32768, 1000), true, false);
        else if (name == "deadzone_y")
            setDeadZones(parseNumber(value, 500, 32768, 1000), false, true);
        else if (name == "deadzone_triggers")
            m_config.triggerDeadZone = parseNumber(value, 500, 32768, 3000);
        else if (name == "dpad_mouse_normalize")
            m_config.dpadMouseNormalize = value != "false" && value != "0";
        else if (name == "dpad_mouse_step")
            m_config.dpadMouseStep = parseNumber(value, 1, 100, 5);
        else if (name == "mouse_delay")
            m_config.mouseDelay = parseNumber(value, 16, 3000, 500);
        else if (name == "absolute_center_x")
            m_config.absoluteCenterX = parseNumber(value, 1, 7680, 320);
        else if (name == "absolute_center_y")
            m_config.absoluteCenterY = parseNumber(value, 1, 4320, 240);
        else if (name == "absolute_step")
            m_config.absoluteStep = parseNumber(value, -7680, 7680, 100);
        else if (name == "absolute_deadzone")
            m_config.absoluteDeadZone = parseNumber(value, 0, 100, 3);
        else if (name == "absolute_rotate")
            m_config.absoluteRotation = parseNumber(value, 0, 271, 0);
        else if (name == "absolute_screen_width" || name == "absolute_screen_height" || name == "deadzone_delay")
            return; // not needed, positions are relative to the size of the screen
        else if (name == "controls")
            m_initial = stateKey(words[0]);
        else if (name == "charset" && words.size() > 1)
            m_config.characterSets[value] = words[1];
        else if (name == "wordset" && words.size() > 1)
        {
            std::vector<std::string> &set = m_config.wordSets[value];
            set.insert(set.end(), words.begin() + 1, words.end());
        } else
        {
            m_used = used;
            warn("Unknown option \"" + name + "\"");
        }
    }

    /** @param simple true if directions like "mouse_movement_up" can be used, same as in older files */
    void bind(GptkState &state, int first, int count, const std::string &name, const std::vector<std::string> &words,
              bool simple)
    {
        const int group = motionGroup(first);
        for (std::size_t i = 0; i < words.size(); i++)
        {
            const std::string word = lower(words[i]);
            GptkMotion motion = GptkMotion::Off;
            const bool relative = word == "mouse_movement" || (simple && startsWith(word, "mouse_movement_"));
            const bool absolute = word == "mouse_absolute" || word == "absolute_mouse_movement" ||
                                  (simple && startsWith(word, "mouse_absolute_"));
            if (relative || absolute)
            {
                if ((count == 1 && !simple) || group < 0 || (absolute && group == 0))
                {
                    warnKey(name, word);
                    return;
                }
                motion = relative ? GptkMotion::Relative : GptkMotion::Absolute;
                for (int input = 0; input < 4; input++)
                    clearKey(state.inputs[static_cast<std::size_t>(GptkDPad + group * 4 + input)]);
                state.motion[static_cast<std::size_t>(group)] = motion;
                continue;
            }

            const auto padGroup = startsWith(word, PAD_PREFIX) ? GROUPS.find(word.substr(5)) : GROUPS.end();
            if (padGroup != GROUPS.end())
            {
                if (count == 1)
                {
                    warnKey(name, word);
                    return;
                }
                const bool analog = group > 0 && padGroup->second != GptkDPad;
                for (int offset = 0; offset < 4; offset++)
                {
                    GptkBinding &binding = state.inputs[static_cast<std::size_t>(first + offset)];
                    clearKey(binding);
                    if (!analog)
                        setPad(binding, padGroup->second + offset);
                }
                if (analog)
                    motion = padGroup->second == GptkLeftStick ? GptkMotion::LeftPadStick : GptkMotion::RightPadStick;
                state.motion[static_cast<std::size_t>(group)] = motion;
                continue;
            }

            const auto action = ACTIONS.find(word);
            const bool needsText = word == "type_text";
            const bool needsState = word == "hold_state" || word == "push_state" || word == "set_state";
            if ((action != ACTIONS.end() && count > 1) || ((needsState || needsText) && i + 1 >= words.size()) ||
                (word == "arrow_keys" && count == 1))
            {
                warnKey(name, word);
                return;
            }
            if (needsState || needsText)
                i++;

            bool changesMotion = true;
            for (int offset = 0; offset < count; offset++)
            {
                static const char *ARROWS[] = {"up", "down", "left", "right"};
                GptkBinding &binding = state.inputs[static_cast<std::size_t>(first + offset)];
                if (action != ACTIONS.end())
                {
                    binding.action = action->second;
                    if (needsState)
                        binding.stateName = stateKey(words[i]);
                    if (needsText)
                        binding.text = words[i];
                } else if (word == "repeat")
                {
                    binding.repeat = true;
                    changesMotion = false;
                } else if (word == "parent" || word == "clear")
                {
                    binding = GptkBinding();
                    if (word == "parent")
                    {
                        binding.action = Action::Parent;
                        motion = GptkMotion::Parent;
                    }
                } else if (addModifier(binding, word, i > 0))
                {
                    changesMotion = false;
                } else if (setKey(binding, word == "arrow_keys" ? ARROWS[offset] : words[i]))
                {
                    binding.action = Action::None;
                } else
                {
                    changesMotion = false;
                    if (word != "\\\"")
                        warnKey(name, word);
                }
            }
            if (changesMotion && group >= 0)
                state.motion[static_cast<std::size_t>(group)] = motion;
        }
    }

    void overlay(GptkState &state, const std::string &name)
    {
        const std::string key = stateKey(name);
        const std::string characters = state.characters;
        const std::string words = state.words;
        if (key == "clear" || key == "parent")
        {
            state = GptkState();
            state.wheelAmount = key == "clear" ? 1 : 0;
            if (key == "parent")
            {
                state.motion.fill(GptkMotion::Parent);
                for (GptkBinding &binding : state.inputs)
                    binding.action = Action::Parent;
            }
        } else if (key == "xbox" && m_config.states.count(key) == 0)
        {
            state = GptkState();
            state.wheelAmount = 1;
            for (int input = 0; input < GptkLeftStick; input++)
                setPad(state.inputs[static_cast<std::size_t>(input)], input);
            state.motion = {GptkMotion::Off, GptkMotion::LeftPadStick, GptkMotion::RightPadStick};
        } else
        {
            const auto other = m_config.states.find(key);
            if (other == m_config.states.end() || &other->second == &state)
            {
                warn("overlay = " + name + " is not possible, only layouts above can be used");
                return;
            }
            state = other->second;
        }
        state.characters = characters;
        state.words = words;
    }

    // ------------------------------------------------------------- common

    void warnKey(const std::string &name, const std::string &word)
    {
        warn("\"" + word + "\" can not be assigned to \"" + name + "\"");
    }

    static void clearKey(GptkBinding &binding)
    {
        binding.action = Action::None;
        binding.target = Target::None;
        binding.code = 0;
    }

    static void setPad(GptkBinding &binding, int input)
    {
        binding.target = Target::Pad;
        binding.code = input;
    }

    /** @param simple true if the names without "add_" are modifiers too */
    static bool addModifier(GptkBinding &binding, const std::string &word, bool simple)
    {
        const std::string name = startsWith(word, "add_") ? word.substr(4) : simple ? word : "";
        const int modifier = name == "shift" ? GptkShift : name == "ctrl" ? GptkCtrl : name == "alt" ? GptkAlt : 0;
        binding.modifiers |= modifier;
        return modifier != 0;
    }

    /** Shift is not added automatically for characters like @, same as in both programs. */
    static bool setKey(GptkBinding &binding, const std::string &word)
    {
        const std::string name = lower(word);
        const auto key = KEYS.find(name);
        const auto button = MOUSE_BUTTONS.find(name);
        bool shift = false;
        if (key != KEYS.end())
        {
            binding.target = Target::Key;
            binding.code = key->second;
        } else if (button != MOUSE_BUTTONS.end())
        {
            binding.target = Target::MouseButton;
            binding.code = button->second;
        } else if (startsWith(name, PAD_PREFIX) && INPUTS.count(name.substr(5)) > 0)
        {
            setPad(binding, INPUTS.at(name.substr(5)));
        } else if (name == "mouse_wheel_up" || name == "mouse_wheel_down")
        {
            // gptokeyb2 really scrolls in the opposite direction, existing files depend on it
            binding.target = Target::Wheel;
            binding.code = name == "mouse_wheel_up" ? -1 : 1;
        } else if (name.size() == 1 && charToEvdev(name[0], shift) != 0)
        {
            binding.target = Target::Key;
            binding.code = charToEvdev(name[0], shift);
        } else
        {
            return false;
        }
        return true;
    }

    void readDeadZoneMode(const std::string &value)
    {
        const auto mode = DEAD_ZONES.find(lower(value));
        if (mode != DEAD_ZONES.end())
            m_config.deadZoneMode = mode->second;
        else
            m_config.deadZoneMode = m_config.classic ? GptkDeadZone::Classic : GptkDeadZone::Axial;
    }

    void setDeadZones(int value, bool x, bool y)
    {
        if (x)
            m_config.keyDeadZoneX = m_config.mouseDeadZoneX = m_config.mouseDeadZoneY = value;
        if (y)
            m_config.keyDeadZoneY = value;
    }

    /** @brief Adds the layouts for text input which the older programs enable by environment variables. */
    void addTextInput(const GptkEnvironment &environment)
    {
        for (const std::string &name : {std::string(MAIN_STATE), m_initial})
        {
            const auto state = m_config.states.find(name);
            if (state == m_config.states.end())
                continue;
            GptkBinding &start = state->second.inputs[GptkStart];
            if (start.stateName == TEXT_HOTKEY_STATE)
                continue;
            if (start.action != Action::None || start.target == Target::Pad || m_config.states.count(TEXT_HOTKEY_STATE) > 0)
            {
                warn("Text input is not available because Start has another function, add it to a layout instead");
                return;
            }
        }
        for (const std::string &name : {std::string(MAIN_STATE), m_initial})
        {
            const auto state = m_config.states.find(name);
            if (state == m_config.states.end())
                continue;
            // Without a combination the original key is sent after the release
            GptkBinding &start = state->second.inputs[GptkStart];
            start.action = Action::HoldState;
            start.stateName = TEXT_HOTKEY_STATE;
            start.afterRelease = true;
            start.repeat = false;
        }

        GptkState &hotkey = m_config.states[TEXT_HOTKEY_STATE];
        overlay(hotkey, "parent");
        if (!environment.textPreset.empty())
        {
            hotkey.inputs[GptkDPad + 2] = GptkBinding();
            hotkey.inputs[GptkDPad + 2].action = Action::TypeText;
            hotkey.inputs[GptkDPad + 2].text = environment.textPreset;
            readStateEntry(hotkey, "right", {"enter"}, false);
        }
        if (!environment.textInput)
            return;
        readStateEntry(hotkey, "down", {"push_state", TEXT_STATE}, false);
        if (m_config.states.count(TEXT_STATE) > 0)
            return; // the file has its own layout

        GptkState &text = m_config.states[TEXT_STATE];
        text.wheelAmount = 1;
        text.characters = environment.textCharacters;
        text.autoCapitals = environment.textCapitals;
        if (!environment.textCapitals)
        {
            // Small letters first
            std::string &characters = m_config.characterSets[text.characters + " lower"];
            characters = m_config.characterSets.at(text.characters);
            for (char &character : characters)
            {
                const unsigned char letter = static_cast<unsigned char>(character);
                character = static_cast<char>(std::isupper(letter) ? std::tolower(letter) : std::toupper(letter));
            }
            text.characters += " lower";
        }
        for (const Entry &entry : parseLines(TEXT_LAYOUT))
            readStateEntry(text, entry.name, split(entry.value), false);
    }

    void connectStates()
    {
        for (auto &item : m_config.states)
        {
            for (const GptkMotion motion : item.second.motion)
                m_config.usesPad |= motion == GptkMotion::LeftPadStick || motion == GptkMotion::RightPadStick;

            for (GptkBinding &binding : item.second.inputs)
            {
                if (binding.target == Target::Pad)
                {
                    m_config.usesPad = true;
                    if (binding.repeat)
                        warn("Buttons of the Xbox controller are not repeated");
                    binding.repeat = false;
                }
                if (binding.action != Action::HoldState && binding.action != Action::PushState &&
                    binding.action != Action::SetState)
                    continue;
                const auto target = m_config.states.find(binding.stateName);
                if (target != m_config.states.end() && target != m_config.states.find(item.first))
                {
                    binding.state = &target->second;
                    continue;
                }
                warn("\"" + item.first + "\" can not change to \"" + binding.stateName + "\"");
                binding.action = Action::None;
            }
        }

        auto initial = m_config.states.find(m_initial);
        if (initial == m_config.states.end())
        {
            warn("There is no layout \"" + m_initial + "\"");
            initial = m_config.states.find(MAIN_STATE);
        }
        m_config.initial = &initial->second;
    }

    GptkConfig m_config;
    std::vector<int> m_hotkeys;
    std::string m_initial = MAIN_STATE;
    /** Lower case */
    std::string m_game;
    /** Current file if it is not the main one, only for messages */
    std::string m_source;
    /** True if there was at least one known entry */
    bool m_used = false;
};

} // namespace

bool isGptkFile(const std::string &path)
{
    if (path == XBOX_PROFILE)
        return true;
    std::ifstream file(path, std::ios::binary);
    char character = '\0';
    if (!file.get(character))
        return false;
    if (character == '\xEF') // byte order mark
        file.ignore(2).get(character);
    while (file && std::isspace(static_cast<unsigned char>(character)))
        file.get(character);
    return file && character != '<';
}

std::string gptkGameName(const std::string &program)
{
    static const char *SUFFIXES[] = {".x86_64", ".x86", ".aarch64", ".arm64", ".armhf", ".arm", ".32", ".64"};
    for (const std::string suffix : SUFFIXES)
    {
        if (program.size() > suffix.size() && endsWith(lower(program), suffix))
            return program.substr(0, program.size() - suffix.size());
    }
    return program;
}

GptkConfig loadGptkConfig(const std::string &path, const GptkEnvironment &environment)
{
    return Parser(path, environment).take();
}

} // namespace amx
