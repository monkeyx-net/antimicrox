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

/* Runs profiles with simulated input and time and compares the generated events. */

#include "app.h"
#include "device.h"
#include "gptkdevice.h"
#include "grab.h"
#include "keymap.h"
#include "log.h"
#include "process.h"
#include "virtualpad.h"

#include <cmath>
#include <csignal>
#include <cstdio>
#include <fcntl.h>
#include <filesystem>
#include <fstream>
#include <functional>
#include <linux/input-event-codes.h>
#include <sstream>
#include <sys/wait.h>
#include <unistd.h>

using namespace amx;

namespace {

int failures = 0;
std::filesystem::path directory;

void check(bool condition, const char *expression, int line)
{
    if (condition)
        return;
    failures++;
    std::printf("  line %d: failed: %s\n", line, expression);
}

void checkEqual(const std::string &actual, const std::string &expected, int line)
{
    if (actual == expected)
        return;
    failures++;
    std::printf("  line %d:\n    expected \"%s\"\n    received \"%s\"\n", line, expected.c_str(), actual.c_str());
}

#define CHECK(condition) check(condition, #condition, __LINE__)
#define EXPECT(actual, expected) checkEqual(actual, expected, __LINE__)

class FakePad;

/** Records keys as "+30 -30" and sums up the movement. */
class FakeOutput : public Output
{
  public:
    void key(int code, bool pressed) override { add((pressed ? "+" : "-") + std::to_string(code)); }
    void mouseButton(int button, bool pressed) override { add((pressed ? "+m" : "-m") + std::to_string(button)); }
    void wheel(int x, int y) override { add("w" + std::to_string(x) + "," + std::to_string(y)); }
    void moveRelative(int x, int y) override
    {
        movedX += x;
        movedY += y;
    }
    void moveAbsolute(const double *x, const double *y) override
    {
        if (x)
            positionX = *x;
        if (y)
            positionY = *y;
    }
    void execute(const std::string &, const std::string &arguments) override { add("run:" + arguments); }
    std::unique_ptr<VirtualPad> createPad() override;

    std::string take()
    {
        std::string result;
        result.swap(m_events);
        return result;
    }

    int movedX = 0;
    int movedY = 0;
    double positionX = -9.0;
    double positionY = -9.0;
    /** Virtual controller or nullptr */
    FakePad *pad = nullptr;

  private:
    void add(const std::string &event) { m_events += (m_events.empty() ? "" : " ") + event; }
    std::string m_events;
};

/** Records the current state */
class FakePad : public VirtualPad
{
  public:
    explicit FakePad(FakeOutput &output)
        : m_output(output)
    {
        m_output.pad = this;
    }
    ~FakePad() override { m_output.pad = nullptr; }

    void send(const PadState &newState) override
    {
        for (std::size_t i = 0; i < PadButtonCount; i++)
            presses += newState.buttons[i] && !state.buttons[i];
        state = newState;
    }
    void poll(Millis) override {}
    Rumble rumble(Millis now) const override { return mixer.level(now); }
    Millis deadline(Millis now) const override { return mixer.deadline(now); }
    int descriptor() const override { return -1; }
    const std::string &devicePath() const override { return m_path; }

    PadState state;
    RumbleMixer mixer;
    int presses = 0;

  private:
    FakeOutput &m_output;
    std::string m_path;
};

std::unique_ptr<VirtualPad> FakeOutput::createPad() { return std::make_unique<FakePad>(*this); }

std::string writeProfile(const std::string &content, const std::string &name = "test.amgp")
{
    const std::filesystem::path path = directory / name;
    std::ofstream(path) << content;
    return path.string();
}

std::string slot(const std::string &mode, int code)
{
    return "<slot><code>" + std::to_string(code) + "</code><mode>" + mode + "</mode></slot>";
}

/** Qt key codes for letters are identical to ASCII */
std::string key(char letter) { return slot("keyboard", letter); }

std::string buttonXml(const std::string &slots, const std::string &options = "", int index = 1,
                      const std::string &element = "button")
{
    return "<" + element + " index=\"" + std::to_string(index) + "\">" + options + "<slots>" + slots + "</slots></" +
           element + ">";
}

std::string profileXml(const std::string &set1, const std::string &set2 = "", const std::string &header = "",
                       const std::string &root = "gamecontroller")
{
    return "<?xml version=\"1.0\"?><" + root + " configversion=\"19\">" + header + "<sets><set index=\"1\">" + set1 +
           "</set><set index=\"2\">" + set2 + "</set></sets></" + root + ">";
}

/** Device with simulated time. */
struct Rig
{
    explicit Rig(const std::string &xml, const std::string &guid = "")
        : context(output)
        , device(std::make_unique<Device>(context, loadProfile(writeProfile(xml)), 0, guid))
    {
        context.now = 1000;
    }

    void wait(int milliseconds)
    {
        device->poll();
        context.poll();
        for (int i = 0; i < milliseconds; i++)
        {
            context.now++;
            // The application sleeps until this time
            if (std::min(device->deadline(), context.deadline()) > context.now)
                continue;
            device->poll();
            context.poll();
        }
    }

    void stick(int x, int y)
    {
        device->axis(0, x);
        device->axis(1, y);
        device->flush();
    }

    std::string press(int button = 0)
    {
        device->button(button, true);
        return output.take();
    }
    std::string release(int button = 0)
    {
        device->button(button, false);
        return output.take();
    }

    std::string tap(int button = 0)
    {
        const std::string pressed = press(button);
        return pressed + release(button);
    }

    FakeOutput output;
    Context context;
    std::unique_ptr<Device> device;
};

std::string plus(int code) { return "+" + std::to_string(code); }
std::string minus(int code) { return "-" + std::to_string(code); }

const std::string A_DOWN = plus(KEY_A), A_UP = minus(KEY_A);
const std::string B_DOWN = plus(KEY_B), B_UP = minus(KEY_B);
const std::string C_DOWN = plus(KEY_C), C_UP = minus(KEY_C);

// ------------------------------------------------------------- key codes

void testKeyMap()
{
    CHECK(profileKeyToEvdev('A') == KEY_A);
    CHECK(profileKeyToEvdev(0x1000004) == KEY_ENTER);
    CHECK(profileKeyToEvdev(0x1000013) == KEY_UP);
    CHECK(profileKeyToEvdev(0x1000030) == KEY_F1);
    CHECK(profileKeyToEvdev(0) == 0);

    bool shift = false;
    const std::string shifted = "ABZ!@#$%^&*()_+{}|:\"<>?~";
    for (const char character : shifted)
        CHECK(charToEvdev(character, shift) != 0 && shift);
    CHECK(charToEvdev('?', shift) == KEY_SLASH);
    CHECK(charToEvdev('z', shift) == KEY_Z && !shift);
    CHECK(charToEvdev('\x80', shift) == 0);
}

void testArguments()
{
    const std::vector<std::string> arguments = splitArguments("a  'b c' \"d'e\"f \"\"");
    CHECK(arguments == (std::vector<std::string>{"a", "b c", "d'ef", ""}));
}

// --------------------------------------------------------------- buttons

void testSimpleButton()
{
    Rig rig(profileXml(buttonXml(key('A') + key('B') + slot("mousebutton", 1))));
    EXPECT(rig.press(), A_DOWN + " " + B_DOWN + " +m1");
    EXPECT(rig.release(), "-m1 " + B_UP + " " + A_UP);
}

void testSharedKey()
{
    Rig rig(profileXml(buttonXml(key('A')) + buttonXml(key('A'), "", 2)));
    EXPECT(rig.press(0), A_DOWN);
    EXPECT(rig.press(1), "");
    EXPECT(rig.release(0), "");
    EXPECT(rig.release(1), A_UP);
}

void testMix()
{
    const std::string mix = "<slot><slots>" + key('A') + key('B') + "</slots><mode>mix</mode></slot>";
    Rig rig(profileXml(buttonXml(mix)));
    EXPECT(rig.press(), A_DOWN + " " + B_DOWN);
    EXPECT(rig.release(), B_UP + " " + A_UP);
}

void testToggle()
{
    Rig rig(profileXml(buttonXml(key('A'), "<toggle>true</toggle>")));
    EXPECT(rig.press(), A_DOWN);
    EXPECT(rig.release(), "");
    EXPECT(rig.press(), "");
    EXPECT(rig.release(), A_UP);
    EXPECT(rig.press(), A_DOWN);
}

void testTurbo()
{
    Rig rig(profileXml(buttonXml(key('A'), "<useturbo>true</useturbo><turbointerval>100</turbointerval>")));
    EXPECT(rig.press(), A_DOWN);
    rig.wait(49);
    EXPECT(rig.output.take(), "");
    rig.wait(1);
    EXPECT(rig.output.take(), A_UP);
    rig.wait(50);
    EXPECT(rig.output.take(), A_DOWN);
    EXPECT(rig.release(), A_UP);
    rig.wait(200);
    EXPECT(rig.output.take(), "");
}

void testPause()
{
    Rig rig(profileXml(buttonXml(key('A') + slot("pause", 50) + key('B'))));
    EXPECT(rig.press(), A_DOWN);
    rig.wait(100); // default time of a key press
    EXPECT(rig.output.take(), A_UP);
    rig.wait(49);
    EXPECT(rig.output.take(), "");
    rig.wait(1);
    EXPECT(rig.output.take(), B_DOWN);
    EXPECT(rig.release(), B_UP);

    // The macro has to finish even if the button is released immediately
    rig.press();
    EXPECT(rig.release(), "");
    rig.wait(300);
    EXPECT(rig.output.take(), A_UP + " " + B_DOWN + " " + B_UP);
}

void testKeyPressTime()
{
    Rig rig(profileXml(buttonXml(slot("keypress", 20) + key('A') + slot("pause", 10) + key('B')), "",
                       "<keyPressTime>50</keyPressTime>"));
    EXPECT(rig.press(), A_DOWN);
    rig.wait(19);
    EXPECT(rig.output.take(), "");
    rig.wait(1);
    EXPECT(rig.output.take(), A_UP);
    rig.wait(10);
    EXPECT(rig.output.take(), B_DOWN);
}

void testHold()
{
    Rig rig(profileXml(buttonXml(key('A') + slot("hold", 200) + key('B'))));
    EXPECT(rig.press(), A_DOWN);
    rig.wait(201);
    EXPECT(rig.output.take(), A_UP + " " + B_DOWN);
    EXPECT(rig.release(), B_UP);

    EXPECT(rig.press(), A_DOWN);
    rig.wait(100);
    EXPECT(rig.release(), A_UP);
    rig.wait(300);
    EXPECT(rig.output.take(), "");
}

void testCycle()
{
    Rig rig(profileXml(buttonXml(key('A') + slot("cycle", 0) + key('B') + slot("cycle", 0) + key('C'),
                                 "<cycleresetactive>true</cycleresetactive><cycleresetinterval>500</cycleresetinterval>")));
    for (int i = 0; i < 2; i++)
    {
        EXPECT(rig.tap(), A_DOWN + A_UP);
        EXPECT(rig.tap(), B_DOWN + B_UP);
        EXPECT(rig.tap(), C_DOWN + C_UP);
    }
    EXPECT(rig.tap(), A_DOWN + A_UP);
    rig.wait(500);
    EXPECT(rig.tap(), A_DOWN + A_UP);
}

void testReleaseSlots()
{
    Rig rig(profileXml(buttonXml(key('A') + slot("release", 0) + key('B') + slot("release", 300) + key('C'))));
    EXPECT(rig.press(), A_DOWN);
    rig.wait(100);
    EXPECT(rig.release().substr(0, A_UP.size() + B_DOWN.size() + 1), A_UP + " " + B_DOWN);
    rig.wait(200);
    EXPECT(rig.output.take(), B_UP);
    rig.press();
    rig.wait(300);
    EXPECT(rig.release(), A_UP + " " + C_DOWN + " " + C_UP);
}

void testDelay()
{
    Rig rig(profileXml(buttonXml(key('A') + slot("delay", 100) + key('B'))));
    EXPECT(rig.press(), A_DOWN);
    rig.wait(101);
    EXPECT(rig.output.take(), B_DOWN);
    EXPECT(rig.release(), B_UP + " " + A_UP);
}

void testDistanceZones()
{
    const std::string slots = key('A') + slot("distance", 50) + key('B');
    Rig rig(profileXml(buttonXml(buttonXml(slots, "", 2, "triggerbutton"),
                                 "<deadZone>1000</deadZone><maxZone>31000</maxZone>", 5, "trigger")));
    // triggerbutton must be a direct child of the trigger
    CHECK(rig.output.take().empty());

    const std::string trigger = "<trigger index=\"5\"><deadZone>1000</deadZone><maxZone>31000</maxZone>" +
                                buttonXml(slots, "", 2, "triggerbutton") + "</trigger>";
    Rig zones(profileXml(trigger));
    zones.device->axis(4, 500);
    EXPECT(zones.output.take(), "");
    zones.device->axis(4, 5000);
    EXPECT(zones.output.take(), A_DOWN);
    zones.device->axis(4, 20000);
    EXPECT(zones.output.take(), A_UP + " " + B_DOWN);
    zones.device->axis(4, 25000);
    EXPECT(zones.output.take(), "");
    zones.device->axis(4, 5000);
    EXPECT(zones.output.take(), B_UP + " " + A_DOWN);
    zones.device->axis(4, 0);
    EXPECT(zones.output.take(), A_UP);
}

void testTextAndExecute()
{
    const std::string script = writeProfile("", "script.sh");
    Rig rig(profileXml(buttonXml("<slot><text>aB</text><mode>textentry</mode></slot><slot><path>" + script +
                                 "</path><arguments>x y</arguments><mode>execute</mode></slot>")));
    EXPECT(rig.press(), "run:x y");
    rig.wait(20);
    EXPECT(rig.output.take(),
           A_DOWN + " " + A_UP + " " + plus(KEY_LEFTSHIFT) + " " + B_DOWN + " " + B_UP + " " + minus(KEY_LEFTSHIFT));
}

void testWheel()
{
    Rig rig(profileXml(buttonXml(slot("mousebutton", 5), "<wheelspeedy>10</wheelspeedy>")));
    EXPECT(rig.press(), "w0,-1");
    rig.wait(250);
    EXPECT(rig.output.take(), "w0,-1 w0,-1");
    rig.release();
    rig.wait(250);
    EXPECT(rig.output.take(), "");
}

// ------------------------------------------------------------------ sets

std::string setSelect(int set, const std::string &condition)
{
    return "<setselect>" + std::to_string(set) + "</setselect><setselectcondition>" + condition + "</setselectcondition>";
}

void testSetChange()
{
    Rig oneWay(profileXml(buttonXml(key('A'), setSelect(2, "one-way")), buttonXml(key('B'))));
    EXPECT(oneWay.press(), A_DOWN);
    CHECK(oneWay.device->currentSet() == 0);
    EXPECT(oneWay.release(), A_UP);
    CHECK(oneWay.device->currentSet() == 1);
    EXPECT(oneWay.tap(), B_DOWN + B_UP);
    CHECK(oneWay.device->currentSet() == 1);

    Rig twoWay(profileXml(buttonXml("", setSelect(2, "two-way"))));
    twoWay.press();
    twoWay.release();
    CHECK(twoWay.device->currentSet() == 1);
    twoWay.press();
    twoWay.release();
    CHECK(twoWay.device->currentSet() == 0);
}

void testWhileHeld()
{
    Rig rig(profileXml(buttonXml("", setSelect(2, "while-held")) + buttonXml(key('A'), "", 2), buttonXml(key('B'), "", 2)));
    EXPECT(rig.press(1), A_DOWN);
    // The pressed button changes its function together with the set
    EXPECT(rig.press(0), A_UP + " " + B_DOWN);
    CHECK(rig.device->currentSet() == 1);
    EXPECT(rig.release(0), B_UP + " " + A_DOWN);
    CHECK(rig.device->currentSet() == 0);
    EXPECT(rig.release(1), A_UP);
}

void testSetChangeSlot()
{
    Rig rig(profileXml(buttonXml(slot("setchange", 1)), buttonXml(slot("setchange", 0))));
    rig.press();
    rig.release();
    CHECK(rig.device->currentSet() == 1);
    rig.press();
    rig.release();
    CHECK(rig.device->currentSet() == 0);
}

void testLoadProfileSlot()
{
    writeProfile(profileXml(""), "other.amgp");
    Rig rig(profileXml(buttonXml(key('A') + "<slot><profile>other.amgp</profile><mode>loadprofile</mode></slot>")));
    EXPECT(rig.press(), A_DOWN + " " + A_UP);
    EXPECT(rig.device->takeProfileRequest(), (directory / "other.amgp").string());
    EXPECT(rig.device->takeProfileRequest(), "");
}

// ------------------------------------------------- sticks, D-pads and axes

std::string stickXml(const std::string &options = "", const std::string &modifier = "")
{
    std::string buttons;
    const char letters[] = "WXDXSXAX"; // up, right, down, left; X for diagonals
    for (int i = 0; i < 8; i++)
        buttons += buttonXml(key(letters[i]), "", i + 1, "stickbutton");
    return "<stick index=\"1\">" + options + buttons + modifier + "</stick>";
}

void testStick()
{
    Rig rig(profileXml(stickXml()));
    rig.stick(5000, 5000);
    EXPECT(rig.output.take(), "");
    rig.stick(0, -20000);
    EXPECT(rig.output.take(), plus(KEY_W));
    rig.stick(15000, -15000);
    EXPECT(rig.output.take(), plus(KEY_D));
    rig.stick(20000, 0);
    EXPECT(rig.output.take(), minus(KEY_W));
    rig.stick(-20000, 1000);
    EXPECT(rig.output.take(), minus(KEY_D) + " " + plus(KEY_A));
    rig.stick(0, 0);
    EXPECT(rig.output.take(), minus(KEY_A));
}

void testStickModes()
{
    Rig eightWay(profileXml(stickXml("<mode>eight-way</mode>")));
    eightWay.stick(15000, -15000);
    EXPECT(eightWay.output.take(), plus(KEY_X));

    Rig fourWay(profileXml(stickXml("<mode>four-way</mode>")));
    fourWay.stick(14000, -15000);
    EXPECT(fourWay.output.take(), plus(KEY_W));
    fourWay.stick(15000, -14000);
    EXPECT(fourWay.output.take(), minus(KEY_W) + " " + plus(KEY_D));

    Rig diagonal(profileXml(stickXml("<mode>diagonal</mode>")));
    diagonal.stick(1000, -20000);
    EXPECT(diagonal.output.take(), plus(KEY_X));
}

void testStickModifier()
{
    const std::string modifier = buttonXml(slot("keyboard", 0x1000020), "", 1, "stickmodifierbutton");
    Rig rig(profileXml(stickXml("<modifierZone>25000</modifierZone>", modifier)));
    rig.stick(0, -20000);
    EXPECT(rig.output.take(), plus(KEY_W));
    rig.stick(0, -30000);
    EXPECT(rig.output.take(), plus(KEY_LEFTSHIFT));
    rig.stick(0, 0);
    EXPECT(rig.output.take(), minus(KEY_W) + " " + minus(KEY_LEFTSHIFT));
}

void testStickDelay()
{
    Rig rig(profileXml(stickXml("<stickDelay>50</stickDelay>")));
    rig.stick(0, -20000);
    rig.wait(49);
    EXPECT(rig.output.take(), "");
    rig.wait(1);
    EXPECT(rig.output.take(), plus(KEY_W));
    rig.stick(0, 0);
    rig.stick(0, -20000);
    rig.wait(100);
    EXPECT(rig.output.take(), "");
}

void testCalibration()
{
    const std::string calibration = "<calibration device=\"0300abcd12\"><stick index=\"0\" offsetx=\"10000\" gainx=\"1\" "
                                    "offsety=\"0\" gainy=\"1\"/></calibration>";
    Rig rig(profileXml(stickXml(), "", calibration), "0300abcd");
    rig.stick(-10000, 0);
    EXPECT(rig.output.take(), "");
    Rig other(profileXml(stickXml(), "", calibration), "0400");
    other.stick(-10000, 0);
    EXPECT(other.output.take(), plus(KEY_A));
}

void testControllerDPad()
{
    std::string buttons;
    for (const auto &item : std::map<int, char>{{1, 'W'}, {2, 'D'}, {4, 'S'}, {8, 'A'}, {3, 'X'}})
        buttons += buttonXml(key(item.second), "", item.first, "dpadbutton");
    Rig rig(profileXml("<dpad index=\"1\">" + buttons + "</dpad>"));
    EXPECT(rig.press(11), plus(KEY_W));
    EXPECT(rig.press(14), plus(KEY_D));
    EXPECT(rig.release(11), minus(KEY_W));
    EXPECT(rig.release(14), minus(KEY_D));

    Rig eightWay(profileXml("<dpad index=\"1\"><mode>eight-way</mode>" + buttons + "</dpad>"));
    EXPECT(eightWay.press(11), plus(KEY_W));
    EXPECT(eightWay.press(14), minus(KEY_W) + " " + plus(KEY_X));
}

void testJoystick()
{
    const std::string associations =
        "<stickAxisAssociation index=\"1\" xAxis=\"1\" yAxis=\"2\"/><vdpadButtonAssociations index=\"1\">"
        "<vdpadButtonAssociation axis=\"0\" button=\"5\" direction=\"1\"/>"
        "<vdpadButtonAssociation axis=\"3\" button=\"1\" direction=\"2\"/></vdpadButtonAssociations>";
    const std::string set = stickXml() + "<dpad index=\"1\">" + buttonXml(key('B'), "", 4, "dpadbutton") + "</dpad>" +
                            "<vdpad index=\"1\">" + buttonXml(key('A'), "", 1, "dpadbutton") +
                            buttonXml(key('C'), "", 2, "dpadbutton") + "</vdpad>" + "<axis index=\"4\">" +
                            buttonXml(key('A'), "", 1, "axisbutton") + buttonXml(key('B'), "", 2, "axisbutton") + "</axis>" +
                            "<axis index=\"5\">" + buttonXml(key('C'), "", 2, "axisbutton") + "</axis>";
    Rig rig(profileXml(set, "", associations, "joystick"));
    rig.stick(0, 20000);
    EXPECT(rig.output.take(), plus(KEY_S));
    rig.stick(0, 0);
    rig.output.take();
    rig.device->hat(0, 4);
    rig.device->hat(0, 0);
    EXPECT(rig.output.take(), B_DOWN + " " + B_UP);
    EXPECT(rig.tap(4), A_DOWN + A_UP);
    rig.device->axis(2, 30000);
    rig.device->axis(2, 0);
    EXPECT(rig.output.take(), C_DOWN + " " + C_UP);
    rig.device->axis(3, -30000);
    rig.device->axis(3, 30000);
    rig.device->axis(3, 0);
    EXPECT(rig.output.take(), A_DOWN + " " + A_UP + " " + B_DOWN + " " + B_UP);

    // Trigger that rests at the negative end
    rig.device->setInitialAxis(4, -32768);
    rig.device->axis(4, -32000);
    EXPECT(rig.output.take(), "");
    rig.device->axis(4, 32767);
    EXPECT(rig.output.take(), C_DOWN);
}

// ----------------------------------------------------------------- mouse

std::string mouseStick(const std::string &options)
{
    std::string buttons;
    for (int i = 0; i < 4; i++)
    {
        const int direction[] = {1, 4, 2, 3};
        buttons += buttonXml(slot("mousemovement", direction[i]), options, 2 * i + 1, "stickbutton");
    }
    return "<stick index=\"1\">" + buttons + "</stick>";
}

void testMouseCursor()
{
    // 50 * 20 pixels per second at full speed
    Rig rig(profileXml(mouseStick("<mouseacceleration>linear</mouseacceleration>")));
    rig.stick(32767, 0);
    rig.wait(1000);
    CHECK(std::abs(rig.output.movedX - 1000) <= 10);
    CHECK(rig.output.movedY == 0);
    rig.stick(0, 0);
    rig.output.movedX = 0;
    rig.wait(100);
    CHECK(rig.output.movedX == 0);

    // Exactly half way between dead zone and maximum
    rig.stick(0, -20000);
    rig.wait(1000);
    CHECK(std::abs(rig.output.movedY + 500) <= 10);
}

void testMousePrecisionIsKept()
{
    // Less than one pixel per step
    Rig rig(profileXml(mouseStick("<mouseacceleration>linear</mouseacceleration><mousespeedx>5</mousespeedx>")));
    rig.stick(20000, 0);
    rig.wait(2000);
    CHECK(std::abs(rig.output.movedX - 100) <= 2);
}

void testMouseSpeedModifier()
{
    Rig rig(profileXml(mouseStick("<mouseacceleration>linear</mouseacceleration>") + buttonXml(slot("mousespeedmod", 50))));
    rig.press();
    rig.stick(32767, 0);
    rig.wait(1000);
    CHECK(std::abs(rig.output.movedX - 500) <= 10);
    rig.release();
    rig.output.movedX = 0;
    rig.wait(1000);
    CHECK(std::abs(rig.output.movedX - 1000) <= 10);
}

void testMouseSpring()
{
    Rig rig(profileXml(mouseStick("<mousemode>spring</mousemode>")));
    rig.stick(32767, 0);
    rig.wait(10);
    CHECK(std::fabs(rig.output.positionX - 1.0) < 0.01 && rig.output.positionY == 0.0);
    rig.stick(-20000, 0);
    rig.wait(10);
    CHECK(std::fabs(rig.output.positionX + 0.5) < 0.01);
    rig.stick(0, 0);
    rig.wait(10);
    CHECK(rig.output.positionX == 0.0);

    Rig relative(
        profileXml(mouseStick("<mousemode>spring</mousemode><relativespring>true</relativespring>"
                              "<mousespringwidth>400</mousespringwidth><mousespringheight>400</mousespringheight>")));
    relative.stick(32767, 0);
    relative.wait(10);
    CHECK(relative.output.movedX == 200);
    relative.stick(0, 0);
    relative.wait(10);
    CHECK(relative.output.movedX == 0);
}

void testExtraAcceleration()
{
    const std::string options =
        "<mouseacceleration>linear</mouseacceleration><extraacceleration>true</extraacceleration>"
        "<accelerationmultiplier>4</accelerationmultiplier><accelextraduration>0.5</accelextraduration>";
    Rig fast(profileXml(mouseStick(options)));
    fast.stick(32000, 0);
    fast.wait(100);
    Rig slow(profileXml(mouseStick(options)));
    for (int x = 8000; x <= 32000; x += 200)
    {
        slow.stick(x, 0);
        slow.wait(10);
    }
    slow.output.movedX = 0;
    slow.wait(100);
    CHECK(std::abs(slow.output.movedX - 100) <= 5);
    CHECK(fast.output.movedX > 2 * slow.output.movedX);
    fast.wait(1000);
    fast.output.movedX = 0;
    fast.wait(100);
    CHECK(std::abs(fast.output.movedX - 100) <= 5);
}

// -------------------------------------------------------------- profiles

bool isRejected(const std::string &content)
{
    try
    {
        loadProfile(writeProfile(content));
        return false;
    } catch (const std::runtime_error &)
    {
        return true;
    }
}

void testInvalidProfiles()
{
    CHECK(isRejected(""));
    CHECK(isRejected("<gamecontroller>"));
    CHECK(isRejected("<html></html>"));
    CHECK(isRejected("<joystick configversion=\"5\"></joystick>"));
    CHECK(!isRejected("<gamecontroller configversion=\"19\"></gamecontroller>"));

    const Profile profile = loadProfile(writeProfile(
        profileXml(buttonXml(slot("unknown", 1) + slot("mousebutton", 77)) + "<sensor index=\"1\"><a>" + key('A') +
                   "</a></sensor>" + "<button index=\"-5\"/><stick index=\"1\"><deadZone>40000</deadZone></stick>")));
    CHECK(profile.warnings.size() == 4);
    CHECK(profile.sets[0].buttons.at(0).slots.empty());
}

/** Starts a script with this name. */
pid_t startScript(const std::string &name, const std::string &content)
{
    const std::string path = writeProfile("#!/bin/sh\n" + content, name);
    std::filesystem::permissions(path, std::filesystem::perms::owner_all);
    const std::string ready = path + ".ready";
    const pid_t pid = ::fork();
    if (pid == 0)
    {
        ::execl(path.c_str(), path.c_str(), ready.c_str(), nullptr);
        ::_exit(127);
    }
    for (int i = 0; i < 200 && !std::filesystem::exists(ready); i++)
        ::usleep(10000);
    CHECK(std::filesystem::exists(ready));
    return pid;
}

int waitForSignal(pid_t pid)
{
    int status = 0;
    ::waitpid(pid, &status, 0);
    return WIFSIGNALED(status) ? WTERMSIG(status) : 0;
}

void testCloseProgram()
{
    // Unique, all programs with the same name get closed
    const std::string name = "amx" + std::to_string(getpid());
    const std::string similar = name + "2";
    const std::string longName = name + "-with-a-long-name";
    const std::string loop = "touch \"$1\"\nwhile true; do sleep 0.05; done\n";
    const pid_t polite = startScript(name, loop);
    const pid_t other = startScript(similar, loop);
    CHECK(closeProgram(name, 2000));
    CHECK(waitForSignal(polite) == SIGTERM);
    CHECK(::waitpid(other, nullptr, WNOHANG) == 0); // similar names are not affected

    setLogLevel(LogLevel::None);
    const pid_t stubborn = startScript(longName, "trap '' TERM\n" + loop);
    CHECK(!closeProgram(longName + "2", 100));
    CHECK(closeProgram(longName, 200));
    CHECK(waitForSignal(stubborn) == SIGKILL);
    CHECK(!closeProgram("amx-not-running", 100));
    CHECK(!closeProgram("", 100));
    setLogLevel(LogLevel::Error);

    CHECK(closeProgram(similar, 2000));
    CHECK(waitForSignal(other) == SIGTERM);
}

void testHotkeyNames()
{
    CHECK(parseHotkey("select+start").size() == 2);
    CHECK(parseHotkey("7+8").size() == 2);
    for (const char *text : {"", "start+", "nothing", "0", "l2"})
    {
        bool rejected = false;
        try
        {
            parseHotkey(text);
        } catch (const std::invalid_argument &)
        {
            rejected = true;
        }
        CHECK(rejected);
    }
}

// ------------------------------------------------------------- gptokeyb

struct GptkRig
{
    explicit GptkRig(const std::string &content)
        : GptkRig(loadGptkConfig(writeProfile(content, "test.gptk")))
    {
    }
    explicit GptkRig(GptkConfig config)
        : context(output)
    {
        context.now = 1000;
        device = std::make_unique<GptkDevice>(context, std::move(config));
    }

    void wait(int milliseconds)
    {
        device->flush();
        device->poll();
        context.poll();
        for (int i = 0; i < milliseconds; i++)
        {
            context.now++;
            // The application sleeps until this time
            if (std::min(device->deadline(), context.deadline()) > context.now)
                continue;
            device->flush();
            device->poll();
            context.poll();
        }
    }

    std::string set(int button, bool pressed)
    {
        device->button(button, pressed);
        device->flush();
        return output.take();
    }
    std::string press(int button) { return set(button, true); }
    std::string release(int button) { return set(button, false); }
    std::string tap(int button)
    {
        const std::string pressed = press(button);
        const std::string released = release(button);
        return pressed + (pressed.empty() || released.empty() ? "" : " ") + released;
    }
    /** @returns the characters that were typed, "<" for backspace */
    std::string typed(int button)
    {
        device->button(button, true);
        device->button(button, false);
        wait(2000);
        std::stringstream events(output.take());
        std::string result;
        std::string event;
        bool shift = false;
        while (events >> event)
        {
            const int code = std::abs(std::atoi(event.c_str()));
            if (code == KEY_LEFTSHIFT)
                shift = event[0] == '+';
            else if (event[0] == '+')
                result += code == KEY_BACKSPACE ? '<' : findCharacter(code, shift);
        }
        return result;
    }
    std::string stick(int x, int y, int first = 0)
    {
        device->axis(first, x);
        device->axis(first + 1, y);
        device->flush();
        return output.take();
    }

    static char findCharacter(int code, bool shift)
    {
        for (char character = '\n'; character < 127; character++)
        {
            bool needsShift = false;
            if (charToEvdev(character, needsShift) == code && needsShift == shift)
                return character;
        }
        return '?';
    }

    FakeOutput output;
    Context context;
    std::unique_ptr<GptkDevice> device;
};

/** SDL indexes */
enum
{
    PadA,
    PadB,
    PadX,
    PadY,
    PadBack,
    PadGuide,
    PadStart,
    PadL3,
    PadR3,
    PadL1,
    PadR1,
    PadUp,
    PadDown,
    PadLeft,
    PadRight
};

void testGptkClassic()
{
    GptkRig rig("# comment\na = b   # comment\nx = add_shift\ny = nothing\na_hk = f4\na_hk = add_alt\nl1 = mouse_left\n");
    EXPECT(rig.tap(PadA), B_DOWN + " " + B_UP);
    EXPECT(rig.tap(PadB), plus(KEY_Z) + " " + minus(KEY_Z)); // not in the file, but there is a default
    EXPECT(rig.press(PadX), plus(KEY_LEFTSHIFT) + " " + C_DOWN);
    EXPECT(rig.release(PadX), C_UP + " " + minus(KEY_LEFTSHIFT));
    EXPECT(rig.tap(PadY), "");
    EXPECT(rig.tap(PadL1), "+m1 -m1");

    // Used as hotkey
    EXPECT(rig.press(PadBack), "");
    EXPECT(rig.press(PadA), plus(KEY_LEFTALT) + " " + plus(KEY_F4));
    EXPECT(rig.release(PadBack), "");
    EXPECT(rig.release(PadA), minus(KEY_F4) + " " + minus(KEY_LEFTALT));
    // Used as key, long enough for games that check their keys once per frame
    rig.tap(PadBack);
    rig.wait(10);
    EXPECT(rig.output.take(), plus(KEY_ESC));
    rig.wait(10);
    EXPECT(rig.output.take(), minus(KEY_ESC));

    EXPECT(rig.stick(14000, 0), "");
    EXPECT(rig.stick(16000, 0), plus(KEY_D));
    EXPECT(rig.stick(-16000, 0), minus(KEY_D) + " " + A_DOWN);
    rig.device->axis(4, 3001);
    EXPECT(rig.output.take(), plus(KEY_HOME));
}

void testGptkClassicMouse()
{
    // The meaning of mouse_scale is different in gptokeyb2
    GptkRig rig("left_analog_up = mouse_movement_up\nmouse_scale = 2048\ndeadzone_x = 2000\nr1 = mouse_slow\n");
    rig.stick(16384, 0);
    rig.wait(159);
    CHECK(rig.output.movedX == 8 * 10);
    rig.press(PadR1);
    rig.wait(160);
    CHECK(rig.output.movedX == 8 * 10 + 4 * 10);
    rig.stick(0, 0);
    CHECK(rig.device->deadline() == NEVER);
}

void testGptkStates()
{
    GptkRig rig("[controls]\nback = hold_state hk\nstart = push_state other\na = a\nb = b\nup = \"up\" repeat\n"
                "[controls:hk]\noverlay = parent\na = c ctrl\n[controls:other]\noverlay = controls\na = pop_state\n");
    EXPECT(rig.tap(PadX), "");
    rig.press(PadBack);
    EXPECT(rig.press(PadA), plus(KEY_LEFTCTRL) + " " + C_DOWN);
    EXPECT(rig.tap(PadB), B_DOWN + " " + B_UP);
    rig.release(PadBack);
    EXPECT(rig.release(PadA), C_UP + " " + minus(KEY_LEFTCTRL));
    EXPECT(rig.tap(PadA), A_DOWN + " " + A_UP);

    rig.tap(PadStart);
    EXPECT(rig.tap(PadB), B_DOWN + " " + B_UP);
    EXPECT(rig.tap(PadA), A_DOWN + " " + A_UP); // returns, the key was copied by the overlay
    CHECK(rig.press(PadStart).empty() && rig.release(PadStart).empty());
    rig.tap(PadA);
    EXPECT(rig.tap(PadA), A_DOWN + " " + A_UP);

    const std::string up = plus(KEY_UP), upUp = minus(KEY_UP);
    EXPECT(rig.press(PadUp), up);
    rig.wait(499);
    EXPECT(rig.output.take(), "");
    rig.wait(61);
    EXPECT(rig.output.take(), upUp + " " + up + " " + upUp + " " + up);
    rig.device.reset();
    EXPECT(rig.output.take(), upUp);
}

void testGptkMouse()
{
    GptkRig rig("[config]\nmouse_delay = 20\ndeadzone_scale = 10\nabsolute_step = 640\n[controls]\n"
                "left_analog = mouse_movement\nright_analog = mouse_absolute\ndpad = mouse_movement\n"
                "a = mouse_wheel_up\nmouse_wheel_amount = 3\n");
    rig.stick(0, -16384);
    rig.wait(99);
    CHECK(rig.output.movedX == 0 && rig.output.movedY == -5 * 5);
    rig.stick(0, 0);
    rig.press(PadRight);
    rig.wait(99);
    CHECK(rig.output.movedX == 5 * 5);
    rig.release(PadRight);
    rig.stick(32767, 0, 2);
    rig.wait(1);
    CHECK(std::abs(rig.output.positionX - 1.0) < 0.01 && std::abs(rig.output.positionY) < 0.01);
    EXPECT(rig.tap(PadA), "w0,-3"); // same direction as gptokeyb2
}

void testGptkText()
{
    GptkRig rig("[config]\ncharset = \"own\" \"Abc\"\nwordset = \"names\" \"Al\" \"Bo b\"\n[controls]\n"
                "a = push_state letters\nb = push_state words\n"
                "[controls:letters]\ncharset = own\nup = prev_letter\ndown = next_letter\nright = add_letter\n"
                "left = remove_letter\nstart = finish_text\nback = cancel_text\n"
                "[controls:words]\nwordset = names\nup = next_word\nstart = finish_text\nback = cancel_text\n");
    EXPECT(rig.typed(PadA), "A");
    EXPECT(rig.typed(PadUp), "<c");
    EXPECT(rig.typed(PadDown), "<A");
    EXPECT(rig.typed(PadDown), "<b");
    EXPECT(rig.typed(PadRight), "b");
    EXPECT(rig.typed(PadLeft), "<");
    EXPECT(rig.typed(PadLeft), "");
    EXPECT(rig.typed(PadStart), "\n");
    EXPECT(rig.typed(PadDown), "");
    EXPECT(rig.typed(PadB), "");
    EXPECT(rig.typed(PadUp), "Bo b");
    EXPECT(rig.typed(PadUp), "<<<<Al");
    EXPECT(rig.typed(PadBack), "<<");
    EXPECT(rig.typed(PadUp), "");
}

void testGptkFiles()
{
    const auto load = [](const std::string &content) { return loadGptkConfig(writeProfile(content, "test.gptk")); };
    CHECK(load("a = b\n").classic);
    CHECK(!load("a = b\nhotkey = c\n").classic);
    CHECK(!load("[controls]\na = b\n").classic);
    CHECK(load("a = b\r\nb = \\\"\r\n").warnings.empty());
    CHECK(load("[controls]\na = wrong\nb = hold_state missing\n[other]\nx = y\n").warnings.size() == 3);
    CHECK(load("[controls]\ndpad = hold_state x\na = arrow_keys\nb = push_state\noverlay = none\n").warnings.size() == 4);
    CHECK(isGptkFile(writeProfile("\n a = b", "test.gptk")));
    CHECK(!isGptkFile(writeProfile(profileXml(""))));
    CHECK(!isGptkFile("/does/not/exist"));

    bool rejected = false;
    try
    {
        load("Just some text\nwithout meaning");
    } catch (const std::runtime_error &)
    {
        rejected = true;
    }
    CHECK(rejected);

    setenv("HOTKEY", "l3", 1);
    GptkRig rig("a = b\na_hk = c\n");
    unsetenv("HOTKEY");
    EXPECT(rig.tap(PadBack), plus(KEY_ESC) + " " + minus(KEY_ESC));
    rig.press(PadL3);
    EXPECT(rig.tap(PadA), C_DOWN + " " + C_UP);
}

void testPadLayouts()
{
    // Everything is passed on except for the changed inputs
    GptkRig rig("[controls]\noverlay = xbox\na = xbox_b\nx = space\nl1 = xbox_l2\nr2 = xbox_y\nhotkey = hold_state hk\n"
                "[controls:hk]\noverlay = parent\nright_analog = mouse_movement\ndpad = xbox_left_analog\n"
                "left_analog = xbox_dpad\ny = clear\n");
    CHECK(rig.output.pad != nullptr);
    const PadState &state = rig.output.pad->state;

    rig.press(PadA);
    CHECK(state.buttons[PadButtonB] && !state.buttons[PadButtonA]);
    EXPECT(rig.tap(PadX), plus(KEY_SPACE) + " " + minus(KEY_SPACE));
    CHECK(!state.buttons[PadButtonX]);
    rig.press(PadL1);
    CHECK(state.axes[PadLeftTrigger] == PAD_TRIGGER_MAX && !state.buttons[PadButtonL1]);
    rig.release(PadL1);

    // Triggers are analog, even below the threshold that is used for keys
    rig.device->axis(4, 1000);
    rig.device->axis(5, 20000);
    rig.device->flush();
    CHECK(state.axes[PadLeftTrigger] == 7 && state.axes[PadRightTrigger] == 0 && state.buttons[PadButtonY]);
    rig.device->axis(4, 32767);
    rig.device->axis(5, -32768);
    rig.device->flush();
    CHECK(state.axes[PadLeftTrigger] == PAD_TRIGGER_MAX && !state.buttons[PadButtonY]);
    rig.device->axis(4, 0);

    rig.stick(-32768, 1234);
    rig.stick(5, -6, 2);
    CHECK(state.axes[PadLeftX] == -32768 && state.axes[PadLeftY] == 1234);
    CHECK(state.axes[PadRightX] == 5 && state.axes[PadRightY] == -6);

    rig.press(PadLeft);
    CHECK(state.axes[PadHatX] == -1);
    rig.press(PadRight);
    CHECK(state.axes[PadHatX] == 0);
    rig.release(PadRight);
    CHECK(state.axes[PadHatX] == -1);
    rig.release(PadLeft);

    rig.press(PadBack);
    CHECK(state.buttons[PadButtonBack]); // the key of the overlay is still used
    CHECK(state.axes[PadLeftX] == 0 && state.axes[PadHatX] == -1 && state.axes[PadRightX] == 0);
    rig.stick(0, 0);
    rig.press(PadUp);
    CHECK(state.axes[PadLeftY] == -32767 && state.axes[PadHatY] == 0);
    rig.press(PadY);
    CHECK(!state.buttons[PadButtonY]);
    rig.stick(32767, 0, 2);
    rig.wait(20);
    CHECK(rig.output.movedX > 0);
    rig.release(PadBack);
    CHECK(state.axes[PadRightX] == 32767);
    // Even a very short press is visible
    const int presses = rig.output.pad->presses;
    rig.device->button(PadStart, true);
    rig.device->button(PadStart, false);
    CHECK(rig.output.pad->presses == presses + 1);

    rig.device.reset();
    CHECK(rig.output.pad == nullptr);
    CHECK(loadGptkConfig(XBOX_PROFILE).usesPad);
    // Existing files may already have a layout with this name
    CHECK(!loadGptkConfig(writeProfile("[controls:xbox]\na = b\n[controls]\noverlay = xbox\n", "test.gptk")).usesPad);
    CHECK(loadGptkConfig(writeProfile("a = xbox_a repeat\n", "test.gptk")).warnings.size() == 1);
    CHECK(loadGptkConfig(writeProfile("a = xbox_dpad\nb = xbox_c\n", "test.gptk")).warnings.size() == 2);
    CHECK(!loadGptkConfig(writeProfile("[controls]\na = b\n", "test.gptk")).usesPad);
}

void testGptkGlobalFile()
{
    const std::string global = writeProfile("repeat_delay = 300\n[config:other]\nrepeat_rate = 99\nmouse_delay = 99\n"
                                            "[config: My Game]\ncontrols = second\nmouse_delay = 40\n"
                                            "[controls]\nb = g\n[strange]\na = b\n",
                                            "global.ini");
    const std::string content = "[config]\nrepeat_delay = 200\nrepeat_rate = 50\n[config:MY GAME]\nrepeat_rate = 70\n"
                                "[config:other]\nrepeat_rate = 80\n[controls]\na = a\nb = b\n[controls:second]\n"
                                "overlay = controls\na = c\n";
    const std::string file = writeProfile(content, "test.gptk");

    const GptkConfig plain = loadGptkConfig(file);
    CHECK(plain.repeatDelay == 200 && plain.repeatInterval == 50 && plain.initial == &plain.states.at("controls"));
    CHECK(plain.warnings.size() == 1);

    const GptkConfig config = loadGptkConfig(file, {global, "my game"});
    CHECK(config.repeatDelay == 300 && config.repeatInterval == 70 && config.mouseDelay == 40);
    CHECK(config.initial == &config.states.at("second"));
    CHECK(config.states.at("controls").inputs[GptkB].code == KEY_G);
    CHECK(config.warnings.size() == 1 && config.warnings[0].compare(0, global.size(), global) == 0);

    // The keys with "_hk" are still converted if the global file has sections with controls
    const GptkConfig simple = loadGptkConfig(writeProfile("overlay = clear\na_hk = x\n", "test.gptk"), {global, ""});
    CHECK(simple.states.count("hk_hotkey") == 1 && simple.repeatDelay == 300);
    CHECK(loadGptkConfig(writeProfile("a = b\n", "test.gptk"), {global, ""}).repeatDelay == 500);
    CHECK(loadGptkConfig(XBOX_PROFILE, {global, ""}).repeatDelay == 500);

    EXPECT(gptkGameName("Game.X86_64"), "Game");
    EXPECT(gptkGameName("game.64"), "game");
    EXPECT(gptkGameName("game.sh"), "game.sh");
    EXPECT(gptkGameName(".arm"), ".arm");
}

void testGptkTextInput()
{
    GptkEnvironment environment;
    environment.textInput = true;
    environment.textPreset = "Al-1 b";
    const std::string file = writeProfile("start = enter\ndown = down\nleft = left\nup = up\n", "test.gptk");

    // Start keeps its key as long as it is not used for a combination
    GptkRig rig(loadGptkConfig(file, environment));
    EXPECT(rig.typed(PadStart), "\n");
    rig.device->button(PadStart, true);
    EXPECT(rig.typed(PadLeft), "Al-1 b");
    EXPECT(rig.typed(PadRight), "\n");
    EXPECT(rig.typed(PadDown), "A");
    EXPECT(rig.typed(PadDown), "");
    rig.device->button(PadStart, false);
    rig.wait(500);
    EXPECT(rig.output.take(), "");

    EXPECT(rig.typed(PadDown), "<B");
    EXPECT(rig.typed(PadR1), "<O");
    EXPECT(rig.typed(PadL1), "<B");
    EXPECT(rig.typed(PadRight), "a");
    EXPECT(rig.typed(PadY), " ");
    EXPECT(rig.typed(PadRight), "A");
    EXPECT(rig.typed(PadX), "<a");
    EXPECT(rig.typed(PadB), "<");
    EXPECT(rig.typed(PadBack), "<<<");

    // Letters are repeated while the button is held and stop with the release
    rig.device->button(PadStart, true);
    EXPECT(rig.typed(PadDown), "A");
    rig.device->button(PadStart, false);
    rig.device->button(PadDown, true);
    rig.wait(3000);
    rig.device->button(PadDown, false);
    rig.wait(100);
    CHECK(rig.output.take().size() > 100);
    rig.wait(2000);
    EXPECT(rig.output.take(), "");
    EXPECT(rig.typed(PadStart), "\n");

    environment.textCapitals = false;
    GptkRig lower(loadGptkConfig(file, environment));
    lower.device->button(PadStart, true);
    EXPECT(lower.typed(PadDown), "a");
    lower.device->button(PadStart, false);
    EXPECT(lower.typed(PadRight), "a");
    EXPECT(lower.typed(PadA), "\n");

    environment.textCharacters = "digits";
    GptkRig digits(loadGptkConfig(file, environment));
    digits.device->button(PadStart, true);
    EXPECT(digits.typed(PadDown), "0");
    digits.device->button(PadStart, false);
    EXPECT(digits.typed(PadUp), "<9");

    // Everything can be used in files as well
    GptkRig own("[controls]\na = type_text \"Hi you\"\n");
    EXPECT(own.typed(PadA), "Hi you");
    const GptkConfig used =
        loadGptkConfig(writeProfile("[controls]\nstart = hold_state x\n[controls:x]\na = b\n", "test.gptk"), environment);
    CHECK(used.warnings.size() == 1 && used.states.count("text_input") == 0);
}

void testRumble()
{
    RumbleMixer mixer;
    mixer.play(3, 1, 0); // unknown effects are ignored
    mixer.upload(0, {{40000, 1000}, 100, 50});
    CHECK(mixer.level(0) == Rumble() && mixer.deadline(0) == NEVER);
    mixer.play(0, 2, 1000);
    CHECK(mixer.level(1049) == Rumble() && mixer.deadline(1000) == 1050);
    CHECK((mixer.level(1050) == Rumble{40000, 1000}) && mixer.deadline(1050) == 1250);
    CHECK(mixer.level(1250) == Rumble());

    mixer.upload(1, {{40000, 0}, 0, 0});
    mixer.play(1, 1, 2000);
    CHECK((mixer.level(99999) == Rumble{40000, 0}));
    mixer.play(0, 1, 2000);
    CHECK((mixer.level(2060) == Rumble{65535, 1000}));
    mixer.upload(1, {{100, 0}, 0, 0}); // changes the running effect
    CHECK((mixer.level(3000) == Rumble{100, 0}));
    mixer.setGain(0);
    CHECK(mixer.level(3000) == Rumble());
    mixer.setGain(65535);
    mixer.play(1, 0, 3000);
    CHECK(mixer.level(3000) == Rumble());
    mixer.play(1, 1, 3000);
    mixer.erase(1);
    CHECK(mixer.level(3000) == Rumble());
}

void testWaitForInput()
{
    int descriptors[2];
    CHECK(::pipe(descriptors) == 0);
    CHECK(!waitForInput({descriptors[0]}, 1));
    CHECK(!waitForInput({}, 1));
    CHECK(::write(descriptors[1], "x", 1) == 1);
    CHECK(waitForInput({descriptors[0]}, 10000));
    ::close(descriptors[0]);
    ::close(descriptors[1]);
}

/** Two controllers have separate virtual controllers which disappear together with the real ones */
void testSdlPads()
{
#if SDL_VERSION_ATLEAST(2, 24, 0)
    Options options;
    options.assignments.push_back({XBOX_PROFILE, ""});
    FakeOutput output;
    setLogLevel(LogLevel::None); // virtual joysticks can not be hidden
    App app(options, output);
    Millis now = 0;
    app.update(now);

    SDL_VirtualJoystickDesc description = {};
    description.version = SDL_VIRTUAL_JOYSTICK_DESC_VERSION;
    description.type = SDL_JOYSTICK_TYPE_GAMECONTROLLER;
    description.naxes = SDL_CONTROLLER_AXIS_MAX;
    description.nbuttons = SDL_CONTROLLER_BUTTON_MAX;
    static Rumble received;
    description.Rumble = [](void *, Uint16 strong, Uint16 weak) {
        received = {strong, weak};
        return 0;
    };
    const int first = SDL_JoystickAttachVirtualEx(&description);
    if (first < 0)
    {
        std::printf("  skipped, no virtual joysticks: %s\n", SDL_GetError());
        setLogLevel(LogLevel::Error);
        return;
    }
    app.update(++now);
    FakePad *firstPad = output.pad;
    CHECK(firstPad != nullptr);
    const int second = SDL_JoystickAttachVirtualEx(&description);
    app.update(++now);
    CHECK(app.deviceCount() == 2 && output.pad != firstPad);

    SDL_Joystick *joystick = SDL_JoystickOpen(first);
    SDL_JoystickSetVirtualButton(joystick, SDL_CONTROLLER_BUTTON_A, 1);
    app.update(++now);
    CHECK(firstPad->state.buttons[PadButtonA] && !output.pad->state.buttons[PadButtonA]);

    firstPad->mixer.upload(0, {{300, 200}, 0, 0});
    firstPad->mixer.play(0, 1, now);
    app.update(++now);
    CHECK((received == Rumble{300, 200}));
    received = Rumble();
    firstPad->mixer.play(0, 0, now);
    app.update(++now);
    CHECK(received == Rumble());
    SDL_JoystickClose(joystick);

    // Real Xbox controllers are not confused with virtual ones
    description.vendor_id = PAD_VENDOR;
    description.product_id = PAD_PRODUCT;
    const int xbox = SDL_JoystickAttachVirtualEx(&description);
    app.update(++now);
    CHECK(app.deviceCount() == 3);
    SDL_JoystickDetachVirtual(xbox);
    app.update(++now);

    SDL_JoystickDetachVirtual(second);
    app.update(++now);
    CHECK(app.deviceCount() == 1);
    setLogLevel(LogLevel::Error);
#endif
}

void testOpenDescriptors()
{
    const std::string path = writeProfile("", "event1");
    const std::string prefix = (directory / "event").string();
    CHECK(openDescriptors(prefix).empty());
    const int descriptor = ::open(path.c_str(), O_RDONLY);
    CHECK(openDescriptors(prefix) == std::set<int>{descriptor});
    ::close(descriptor);
    CHECK(openDescriptors(prefix).empty());
}

void testReleaseOnExit()
{
    Rig rig(profileXml(buttonXml(key('A'), "<toggle>true</toggle>") + stickXml()));
    rig.press();
    rig.release();
    rig.stick(0, -20000);
    rig.output.take();
    rig.device.reset();
    EXPECT(rig.output.take(), A_UP + " " + minus(KEY_W));
}

// ------------------------------------------------------------------- SDL

void testSdl()
{
#if SDL_VERSION_ATLEAST(2, 24, 0)
    Options options;
    options.quitHotkey = parseHotkey("select+start");
    options.assignments.push_back({writeProfile(profileXml(buttonXml(key('A')) + stickXml())), ""});
    FakeOutput output;
    {
        App app(options, output);
        Millis now = 0;
        app.update(now);
        const int index = SDL_JoystickAttachVirtual(SDL_JOYSTICK_TYPE_GAMECONTROLLER, SDL_CONTROLLER_AXIS_MAX,
                                                    SDL_CONTROLLER_BUTTON_MAX, 0);
        if (index < 0)
        {
            std::printf("  skipped, no virtual joysticks: %s\n", SDL_GetError());
            return;
        }
        app.update(++now);
        CHECK(app.deviceCount() == 1);
        SDL_Joystick *joystick = SDL_JoystickOpen(index);

        SDL_JoystickSetVirtualButton(joystick, 0, 1);
        app.update(++now);
        EXPECT(output.take(), A_DOWN);
        SDL_JoystickSetVirtualAxis(joystick, SDL_CONTROLLER_AXIS_LEFTY, -30000);
        app.update(++now);
        EXPECT(output.take(), plus(KEY_W));
        app.reloadProfiles();
        EXPECT(output.take(), A_UP + " " + minus(KEY_W));

        SDL_JoystickSetVirtualButton(joystick, 0, 0);
        app.update(++now);
        SDL_JoystickSetVirtualButton(joystick, 0, 1);
        app.update(++now);
        EXPECT(output.take(), A_DOWN);

        SDL_JoystickSetVirtualButton(joystick, SDL_CONTROLLER_BUTTON_START, 1);
        app.update(++now);
        CHECK(!app.quitRequested());
        SDL_JoystickSetVirtualButton(joystick, SDL_CONTROLLER_BUTTON_BACK, 1);
        app.update(++now);
        CHECK(app.quitRequested());

        // The type of the file can change when it is loaded again
        std::ofstream(directory / "test.amgp") << "a = a\n";
        app.reloadProfiles();
        EXPECT(output.take(), A_UP);
        SDL_JoystickSetVirtualButton(joystick, 0, 0);
        app.update(++now);
        SDL_JoystickSetVirtualButton(joystick, 0, 1);
        app.update(++now);
        EXPECT(output.take(), A_DOWN);

        // All keys have to be released if the controller gets disconnected
        SDL_JoystickClose(joystick);
        SDL_JoystickDetachVirtual(index);
        app.update(++now);
        EXPECT(output.take(), A_UP);
        CHECK(app.deviceCount() == 0);
    }
#else
    std::printf("  skipped, SDL is too old\n");
#endif
}

} // namespace

int main()
{
    setLogLevel(LogLevel::Error);
    directory = std::filesystem::temp_directory_path() / ("antimicroxd-tests-" + std::to_string(getpid()));
    std::filesystem::create_directory(directory);

#define TEST(name)                                                                                                          \
    {                                                                                                                       \
        #name, name                                                                                                         \
    }
    const std::vector<std::pair<const char *, std::function<void()>>> tests = {TEST(testKeyMap),
                                                                               TEST(testArguments),
                                                                               TEST(testSimpleButton),
                                                                               TEST(testSharedKey),
                                                                               TEST(testMix),
                                                                               TEST(testToggle),
                                                                               TEST(testTurbo),
                                                                               TEST(testPause),
                                                                               TEST(testKeyPressTime),
                                                                               TEST(testHold),
                                                                               TEST(testCycle),
                                                                               TEST(testReleaseSlots),
                                                                               TEST(testDelay),
                                                                               TEST(testDistanceZones),
                                                                               TEST(testTextAndExecute),
                                                                               TEST(testWheel),
                                                                               TEST(testSetChange),
                                                                               TEST(testWhileHeld),
                                                                               TEST(testSetChangeSlot),
                                                                               TEST(testLoadProfileSlot),
                                                                               TEST(testStick),
                                                                               TEST(testStickModes),
                                                                               TEST(testStickModifier),
                                                                               TEST(testStickDelay),
                                                                               TEST(testCalibration),
                                                                               TEST(testControllerDPad),
                                                                               TEST(testJoystick),
                                                                               TEST(testMouseCursor),
                                                                               TEST(testMousePrecisionIsKept),
                                                                               TEST(testMouseSpeedModifier),
                                                                               TEST(testMouseSpring),
                                                                               TEST(testExtraAcceleration),
                                                                               TEST(testInvalidProfiles),
                                                                               TEST(testCloseProgram),
                                                                               TEST(testHotkeyNames),
                                                                               TEST(testGptkClassic),
                                                                               TEST(testGptkClassicMouse),
                                                                               TEST(testGptkStates),
                                                                               TEST(testGptkMouse),
                                                                               TEST(testGptkText),
                                                                               TEST(testGptkFiles),
                                                                               TEST(testPadLayouts),
                                                                               TEST(testGptkGlobalFile),
                                                                               TEST(testGptkTextInput),
                                                                               TEST(testRumble),
                                                                               TEST(testWaitForInput),
                                                                               TEST(testSdlPads),
                                                                               TEST(testOpenDescriptors),
                                                                               TEST(testReleaseOnExit),
                                                                               TEST(testSdl)};
#undef TEST

    for (const auto &test : tests)
    {
        std::printf("%s\n", test.first);
        try
        {
            test.second();
        } catch (const std::exception &error)
        {
            failures++;
            std::printf("  unexpected exception: %s\n", error.what());
        }
    }

    std::filesystem::remove_all(directory);
    std::printf("%zu tests, %d failures\n", tests.size(), failures);
    return failures == 0 ? 0 : 1;
}
