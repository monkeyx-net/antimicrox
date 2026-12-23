# antimicroxd

Gamepad to keyboard and mouse mapper for Linux without a graphical interface. It uses the profiles (`.amgp`) created by AntiMicroX or the configuration files of gptokeyb and gptokeyb2, but it does not need Qt, X11 or Wayland. This makes it suitable for handhelds and other small devices.

Dependencies: SDL2 (2.0.14 or newer recommended), pugixml, a C++17 compiler and the `uinput` kernel module.

## Building

    cmake -S daemon -B build-daemon
    cmake --build build-daemon
    sudo cmake --install build-daemon

Add `-DWITH_TESTS=ON` to build the tests and run them with `ctest --test-dir build-daemon` (CMake 3.20+).

The installation contains a list of controller mappings and an udev rule that gives the user of the active session access to `/dev/uinput`. The rule is applied after a reboot. The main application installs the same files, so if you package both you have to put them into a common package.

### ARM handhelds

    daemon/package-arm.sh build-arm

This creates `build-arm/antimicroxd-arm.tar.gz` with programs for 64-bit (`aarch64`) and 32-bit (`armhf`) systems on any x86_64 computer. They need glibc 2.17 or newer and do not have to be installed:

    chmod +x antimicroxd.aarch64
    ./antimicroxd.aarch64 --mappings gamecontrollerdb.txt --list

- `uname -m` shows the type of the kernel. Some devices combine a 64-bit kernel with 32-bit programs, use `armhf` if the other one fails with "not found".
- Most handheld systems already set `SDL_GAMECONTROLLERCONFIG` for their built-in controls or have their own mapping file, `--mappings` is not needed then.
- The programs use the SDL of the device (2.0.9 or newer) because it may be adapted to the hardware. `--bundled-sdl` selects their own small copy that only supports controllers. It needs about a third of the memory, because the SDL of most systems also loads libraries for sound and graphics. It is also used, with a warning, if the device has no suitable SDL. `--log-level debug` shows the version.
- `/dev/uinput` has to be accessible. Many handhelds run everything as root, otherwise use `sudo` or the udev rule.

## Usage

Create the profile with AntiMicroX on any computer, copy it to the device and run:

    antimicroxd profile.amgp

| Task                                             | Command                                                                  |
| ------------------------------------------------ | ------------------------------------------------------------------------ |
| Show connected controllers                       | `antimicroxd --list`                                                     |
| Check if everything in a profile is supported    | `antimicroxd --check profile.amgp`                                       |
| See the generated events without sending them    | `antimicroxd --dry-run profile.amgp`                                     |
| Different profiles for two controllers           | `antimicroxd -p first.amgp -c 1 -p second.amgp -c 2`                     |
| Reload changed profiles                          | `pkill -HUP antimicroxd`                                                 |

`antimicroxd --help` lists all options. Controllers can be connected and disconnected at any time.

Profiles of "game controllers" need a controller mapping known by SDL. If yours is missing add it with `--mappings FILE` or the `SDL_GAMECONTROLLERCONFIG` environment variable.

### Files of gptokeyb and gptokeyb2

    antimicroxd --quit-program game game.gptk

The type of the file is detected by its content, the name does not matter. Both programs use different defaults and units, so antimicroxd distinguishes them: files with sections (`[controls]`) or other features of gptokeyb2 (for example `hotkey`, `dpad` or `overlay`) follow the rules of gptokeyb2, everything else the rules of the first gptokeyb. `--check` shows which one was selected and lists everything that can not be used.

Layouts (`hold_state`, `push_state`, `overlay`...), `_hk` hotkeys, key repeat, mouse movement with all dead zone modes, `mouse_absolute` and text input with `charset` and `wordset` are supported. The `HOTKEY` environment variable changes the hotkey of the file, it does not affect `--quit-program`.

Not supported:

- `exclusive`, use `--grab`

`mouse_wheel_up` scrolls down and `mouse_wheel_down` scrolls up. This is what gptokeyb2 does, so existing files keep their direction. `--startSet` and `--mouse-rate` have no effect for these files.

### Settings for all games and for single games

Settings in `~/.config/gptokeyb2.ini` override the ones of every file that follows the rules of gptokeyb2:

    [config]                    # all games
    deadzone = 2000

    [config:doom]               # only this game
    mouse_scale = 3000
    controls = shooter          # layout to start with

    [controls:shooter]
    overlay = controls
    r2 = mouse_left

- `[config:NAME]` can be used in the file of the game as well. The name is the program of `--quit-program` without suffixes like `.x86_64` or the value of `--game`, upper and lower case do not matter.
- These sections contain options and not buttons. Use `controls` to select a layout with other buttons.
- `--global-config FILE` uses another file and `--global-config none` ignores it. `--check FILE --game NAME` shows what is used.
- Files that follow the rules of the first gptokeyb ignore the global file because their numbers have a different meaning. Move their content below the line `[controls]` to change this, options belong to `[config]`.
- gptokeyb2 uses all but the first line of sections for other games by mistake, antimicroxd does not.

### Text input

`--text-input` or the variable `TEXTINPUTINTERACTIVE=Y` adds a text input to every gptokeyb file. Start + Down opens it, the text appears directly in the game:

| Button | Function |
|---|---|
| Up, Down | Change the letter, hold to repeat |
| L1, R1 | Jump 13 letters |
| Right | Next letter |
| Left, B | Remove the last letter, hold to repeat |
| X | Capital or small letter |
| Y | Space |
| Start, A | Enter and close |
| Select | Remove the text and close |

`--text-preset TEXT` or `TEXTINPUTPRESET` types a fixed text with Start + Left and presses enter with Start + Right. `TEXTINPUTNOAUTOCAPITALS=Y`, `TEXTINPUTNUMBERSONLY=Y` and `TEXTINPUTADDEXTRASYMBOLS=Y` work as in gptokeyb. Start sends its normal key when it is released without a combination. A closes the text input as in the first gptokeyb, in gptokeyb2 it adds a letter.

The buttons can be changed with a layout `[controls:text_input]`. Files can also use the following. `type_text`, `auto_capitals`, `jump_forward` and `jump_back` are additions which gptokeyb2 does not know:

    [controls]
    y = type_text "Player 1"     # types a text, works everywhere

    [controls:names]
    charset = extended
    auto_capitals = true         # small letters after the first one, capital ones after a space
    up = prev_letter repeat      # repeat works for all letter and word functions
    r1 = jump_forward repeat     # 13 letters, also jump_back

### Virtual Xbox controller

Some games only accept an Xbox controller. `--xbox` replaces every controller with a virtual Xbox 360 controller:

    antimicroxd --xbox --quit-program game

- Every controller gets its own virtual one, so games for several players work. It appears and disappears together with the real one.
- The real controller is hidden automatically as described below, games would receive everything twice otherwise.
- Vibration is passed on to the real controller if SDL supports it for this device.
- Triggers and sticks stay analog.

Controllers that SDL does not know need a mapping (`--mappings`). `--xbox -c 0 -p profile.amgp -c 1` uses different modes for two controllers.

Files with the syntax of gptokeyb2 can swap buttons or combine the virtual controller with keys and the mouse. gptokeyb2 itself does not understand these additions:

    [controls]
    overlay = xbox              # everything is passed on, except for:
    a = xbox_b
    b = xbox_a
    l3 = esc
    hotkey = hold_state mouse

    [controls:mouse]            # while the hotkey is held
    overlay = parent
    right_analog = mouse_movement
    r1 = mouse_left

`xbox_` can be followed by the name of any button (`xbox_l2`, `xbox_start`, `xbox_guide`...), direction (`xbox_up`, `xbox_left_analog_up`...), `xbox_dpad`, `xbox_left_analog` or `xbox_right_analog`. Without `overlay = xbox` only the buttons in the file do something. Profiles of AntiMicroX (`.amgp`) have no such actions.

### Hiding the controller from other programs

Many games support controllers themselves. If you map a button to a key such a game receives both, the button and the key. `--grab` prevents this:

    antimicroxd --grab profile.amgp

- Only controllers with a profile are hidden. They are available again as soon as antimicroxd exits.
- Nothing else receives their input meanwhile, including hotkey daemons, launchers and on-screen menus of the system. Buttons without a mapping do nothing.
- Games still see that a controller is connected, it just seems to be idle. Some show button symbols of the controller because of this.
- Programs which access the controller directly through hidraw or USB, for example Steam, are not affected.

### Closing the game with the controller

    antimicroxd --grab --quit-program game profile.amgp

Start + Select closes the program and antimicroxd. The program gets 5 seconds to exit on its own, afterwards it is killed.

- The name has to match exactly. `ps -A` shows it while the game is running. Games started by an interpreter or emulator may have the name of that program, for example `box64`.
- All programs with this name are closed.
- `--quit-hotkey guide` or `--quit-hotkey l1+r1+start` selects other buttons. Possible are `a`, `b`, `x`, `y`, `back` (`select`), `start`, `guide`, `l1`, `r1`, `l3`, `r3`, `dpup`, `dpdown`, `dpleft` and `dpright`, but not the triggers.
- Joystick profiles need the button numbers shown by AntiMicroX: `--quit-hotkey 7+8`
- Without `--quit-program` the hotkey stops only antimicroxd.
- Keys assigned to these buttons are still sent when you press them.

### systemd service

    [Unit]
    Description=Gamepad mapper

    [Service]
    ExecStart=/usr/bin/antimicroxd /etc/antimicroxd/profile.amgp
    ExecReload=/bin/kill -HUP $MAINPID
    Restart=on-failure

    [Install]
    WantedBy=multi-user.target

## Differences to AntiMicroX

Not supported:

- editing of profiles
- gyroscope and accelerometer mappings
- haptic feedback of triggers
- automatic profile switching depending on the active window
- output through XTest, only uinput is used
- joystick profiles of version 2 to 5, open and save them with AntiMicroX first

Behaves differently:

- Text entries are typed for the US keyboard layout. Characters outside of ASCII are skipped.
- Spring mode uses the size of the first connected display, set `--screen` if it is wrong. The screen selected in the settings of AntiMicroX is ignored.
- Relative spring mode moves the mouse relative to its position and does not know about the borders of the screen.
- Native key codes that were stored while AntiMicroX used XTest could be mapped to wrong keys. Assign such keys again while AntiMicroX uses uinput.
- Mouse smoothing is not available.

## Source code

- `profile` reads the XML file, `gptkconfig` the files of gptokeyb
- `device` converts sticks, axes and D-pads to buttons and manages the sets
- `button` runs the actions of a single button
- `mouse` combines the movement of all buttons
- `gptkdevice` replaces `device`, `button` and `mouse` for files of gptokeyb, `mapper` is the common interface
- `virtualpad` describes the virtual Xbox controller and calculates the vibration, `uinputpad` implements it
- `app` connects SDL with the devices, it is the only part that depends on SDL
- `sdl` selects the SDL of the system or the bundled one
- `output` is the interface for generated events, implemented by `uinputoutput` and `traceoutput`
