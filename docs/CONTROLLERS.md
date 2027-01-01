# Controllers

NR Engine gives the game a PlayStation controller on port 1 and, optionally,
on port 2: a **DualShock**, with two sticks and two motors, or a **digital**
one, with buttons only ([below](#dualshock-or-digital)). Each port can be driven
by the keyboard and by one game controller at the same time. Everything is
configured in the launcher's **Controls** tab; the engine window has no
controller menu.

## What each button does in a race

With the game's first layout (its Controller screen has six; the last three
change gears by hand). Checked one by one by `nrtests`
([section 7](#7-validation-status)):

| PlayStation | Player 1 key | In a race |
|---|---|---|
| D-pad left, right; left stick of a DualShock | arrow keys | steer; the stick as far as it is pushed |
| ✕ | Z | accelerate |
| ▢ | A | brake; held from a stop on, backwards |
| ◯ | X | the other brake: to a stop, never backwards |
| R2 | R | use the power-up |
| △ | S | back on the road, from a stop |
| L2 or Select | E or Space | camera |
| L1 | Q | speedometer |
| R1 | W | rear-view mirror, while it is held |
| D-pad up | arrow up | horn |
| Start | Enter | pause |

The sticks' own buttons (L3, R3) do nothing in this game.

## DualShock or digital

`pad1.type` and `pad2.type` (launcher: the list beside the controller):

| Type | What the game finds |
|---|---|
| `auto` (default) | a DualShock when the controller has two sticks, a digital one otherwise (and with the keyboard alone) |
| `dualshock` | always a DualShock; with the keyboard its sticks rest in the middle |
| `digital` | always a digital controller, as in every version before 0.0.6 |

The game does the rest, as on the console: it leaves the middle quarter of the
stick alone, steers in proportion beyond it, and sets the two motors when the car hits
something or is hit. The D-pad steers with a DualShock too. Vibration is
switched off on the game's own Controller screen, and saved with the profile.
The motors need a controller read through the system driver; through direct USB
the sticks work, but nothing is sent to the controller. They stop while the
engine's own pause dialog is open.

## 1. Two ways to read a controller

The launcher lists every controller it can see, each tagged with how it is
read:

| Tag in the launcher | How it works | When to use it |
|---|---|---|
| **system driver** | SDL2 reads the controller through the operating system's driver (XInput, DirectInput/Raw Input or HID on Windows; evdev on Linux). Controllers known to SDL's controller database get the standard layout automatically (south button = ✕, east = ◯, west = ▢, north = △) | first choice for every controller: Xbox, PlayStation, Switch, 8BitDo, Logitech and most branded pads |
| **direct USB** | the engine opens the USB HID device itself (Windows: `hid.dll` + SetupAPI; Linux: `/dev/hidrawN`), parses its HID report descriptor and reads the raw reports | generic pads and PS1/PS2-to-USB adapters that the system driver maps badly, report the D-pad strangely, or are missing from SDL's database |
| **no permission** | the device exists but the current user cannot open its raw HID node (Linux) | install the udev rule (section 4) or use "system driver" |

"Automatic" (the default) uses the first controller seen through the system
driver for port 1 and the second for port 2.

Keyboards, mice and other non-game HID devices are never listed for direct
reading: only HID collections with the Generic Desktop usage *Joystick* or
*Game Pad* or *Multi-axis Controller* are considered.

## 2. Generic controllers most people own

Most cheap "USB gamepads" sold since the 2000s are built on a handful of
controller chips. These were the targets for the default layouts and the udev
rule:

| Vendor ID | Typical names | Notes |
|---|---|---|
| `0079` (DragonRise) | "Generic USB Joystick", "USB Gamepad", "PC TWIN SHOCK", many SNES/PS-style clones (`0079:0006`, `0079:0011`, `0079:181c`) | the most common generic chip. Different products share the same VID:PID but number their buttons differently, so SDL cannot tell them apart by ID and may choose a wrong layout ([SDL forum report](https://discourse.libsdl.org/t/duplicated-conflicting-guids-for-the-dragonrise-pc-twin-shock-controllers/24112)). Use direct USB or remap in the launcher |
| `0810` (Personal Communication Systems) | "Twin USB Joystick", PS1/PS2 to USB adapters (`0810:0001`, `0810:0003`) | two-port adapters appear as two devices |
| `0e8f` (GreenAsia / Mayflash) | "MaxFire", Mayflash PS/SNES adapters | |
| `0583` (Padix / Rockfire) | SNES-style USB pads (`0583:2060`) | D-pad reported as two axes |
| `12bd`, `2563` (ShanWan), `11c0`/`11c1` (Betop), `1a34` | unbranded pads, PS3-style clones | |
| `046d` (Logitech) | Dual Action (`c216`), RumblePad 2 (`c218`), F310/F510/F710 in DirectInput mode (`c219`) | well supported through the system driver |
| `054c` (Sony), `057e` (Nintendo), `2dc8` (8BitDo), `0f0d` (HORI), `0738` (Mad Catz), `044f` (Thrustmaster), `06a3` (Saitek), `0e6f` (PDP), `20d6` (PowerA), `2e24` (Hyperkin) | branded pads | normally best through the system driver. The udev rule matches Sony and Nintendo by controller product ID only and does not match 8BitDo, Mad Catz or Saitek (they also make keyboards/mice; see section 4) |

Default layout used for unmapped and direct-USB generic pads (the numbering of
the classic "PC Twin Shock" boards; button numbers start at 0):

| PlayStation | Default binding |
|---|---|
| D-pad | hat 0, or axes 0/1 when the pad has no hat |
| △ ◯ ✕ ▢ | buttons 0, 1, 2, 3 |
| L2 R2 L1 R1 | buttons 4, 5, 6, 7 |
| Select / Start | buttons 8 / 9 |

Clones differ, so every button can be re-bound.

## 3. Binding buttons in the launcher

1. Open **Controls**, choose **Player 1** or **Player 2**.
2. Pick the device (or "Keyboard only" / "Automatic (first controller found)").
3. Click the *Controller* column of a PlayStation button and press the button
   (or move the stick/D-pad) you want. Click the *Keyboard* column to bind a key.
   A button lights up while its key or its controller button is held, so this page
   is also the quickest check of a controller.
4. "Left stick also moves the D-pad" lets the stick steer with a digital
   controller. A DualShock steers with it anyway.
5. The line under the table shows where the two sticks are (0/0 in the middle, up
   to ±127). **Test vibration** runs both motors for a second, or says that none
   answers.
6. **Restore defaults** restores the standard bindings and the automatic type;
   **Save** writes `nrengine.ini`.

Binding names stored in `nrengine.ini` (`[pad1]`, `[pad2]`):

| Form | Meaning |
|---|---|
| `a`, `b`, `x`, `y`, `leftshoulder`, `dpup`, `lefttrigger`, `leftx-`… | SDL standard controller names (mapped controllers) |
| `b3` | raw button 3 |
| `a1-`, `a0+` | raw axis 1 negative, axis 0 positive |
| `h0.up` | hat 0, up |

The device is stored as `sdl:<GUID>@n` (system driver) or
`hid:<vid>:<pid>@n` (direct USB), where `n` distinguishes identical
controllers.

## 4. Linux: permission for direct USB reading

`/dev/hidrawN` nodes belong to root by default. The `.deb` package installs
`/usr/lib/udev/rules.d/70-nrengine-gamepads.rules`, which gives the user
logged in at the computer (systemd-logind `uaccess`) read access to hidraw
nodes **only** of game controllers: whole vendors that make nothing else, and
known controller product IDs for Sony and Nintendo. Vendors that also make
keyboards or mice (for example 8BitDo, Mad Catz, Saitek) are not matched as a
whole, because read access to a keyboard's hidraw node would let any program
of the user read what is typed. Without the package:

```sh
sudo cp packaging/linux/70-nrengine-gamepads.rules /etc/udev/rules.d/
sudo udevadm control --reload-rules
sudo udevadm trigger --subsystem-match=hidraw
```

Then unplug and plug the controller again. To allow another controller, add a
line with its vendor **and product** ID (shown in the launcher and by `lsusb`
as `vendor:product`) to a local file such as
`/etc/udev/rules.d/71-my-gamepad.rules`:

```
KERNEL=="hidraw*", ATTRS{idVendor}=="1234", ATTRS{idProduct}=="5678", TAG+="uaccess"
```

Match the product ID, not only the vendor, unless you are sure the vendor
makes no keyboards.

The system-driver path needs no rule: SDL2 reads `/dev/input/event*`, which
desktop distributions already open to the logged-in user.

## 5. Windows notes

- Direct USB reading uses the standard HID class driver that Windows loads for
  every USB gamepad; no extra driver (no libusb, no Zadig) is needed. Devices
  whose driver was replaced by WinUSB/libusb are not visible to HID.
- XInput controllers (Xbox) are exposed by Windows to HID without their
  triggers as separate axes; use them through the system driver.

## 6. Keyboard defaults

| PlayStation | Player 1 key |
|---|---|
| D-pad | arrow keys |
| ✕ / ◯ / ▢ / △ | Z / X / A / S |
| L1 / R1 / L2 / R2 | Q / W / E / R |
| Start / Select | Enter / Space |

Player 2 has no keys by default. Engine keys: **Esc** pause and quit dialog,
**F11** full screen, **F12** screenshot.

## 7. Validation status

What a program can check, checked on 2027-01-01 (`claude-features-v8`):

| Part of the way from the hand to the game | How |
|---|---|
| Controller to SDL to the engine: the 14 buttons, both triggers, the left stick in six positions, both motors | a virtual controller made by SDL itself (`nr_sdl_tests`, in CTest; Windows, Debian 13, Ubuntu 26.04) |
| Direct USB: report descriptors and reports | synthetic ones: a "PC Twin Shock"-style pad with 5 axes, a hat, 12 buttons and vendor padding; a game pad with report IDs (`nrtests`) |
| Engine to the controller port: the protocol of the digital controller and of the DualShock, with its configuration mode | byte by byte (`nrtests`, group `controllers`) |
| Port to the game: the twelve actions of the table above, the brake backwards, the stick at two distances, the motors after a crash | the same moment of a race again and again, one button each time (`nrtests`, run `controls`) |
| The game against the reference emulator with a DualShock: what it finds, 700 steps steered with the stick and the D-pad, what it sends to the motors | the same bytes ([TESTS.md](TESTS.md#against-another-emulator-ref_comparepy)) |
| Two players, each with a controller, four laps on a split screen to the finish | `nrtests`, run `drive2p` |

**Still open: a real controller in a real hand.** None was connected to the
computers this was developed on. Direct USB reading has not met real
hardware either.

### The test by hand

About ten minutes per controller; no tools are needed. Note the name and the VID:PID the
launcher shows, and whether it was read by "system driver" or "direct USB".

1. Launcher, **Controls**: plug the controller in. It appears in the list
   without a restart.
2. Press each button, the D-pad and the triggers: the right row lights up, and
   only that one. Rebind what does not.
3. Move both sticks: the numbers go to about ±127 on each side and back to
   almost 0.
4. **Test vibration**: a strong and a weak motor, for one second.
5. Play a Single Race with the type on automatic and do the eleven lines of the
   table at the top once each. Push the stick half and then whole: the car turns more.
6. Hit a wall: the controller shakes, and stops. Open the engine's pause dialog (Esc)
   while it shakes: it stops.
7. Pull the cable out during the race and plug it in again: the race goes on and
   the controller works.
8. The same race with the type on digital: the stick steers all or nothing, no
   vibration.
9. With two controllers: port 2 on, "2 Players" in the menu, a whole race. Each
   controller moves its own car and only that one shakes.

Please report what differs with the controller's name, VID:PID and the engine
log.

Descriptors with report sizes or counts that cannot fit a report (over 64 K
bits) are refused, so a faulty device cannot stall the parser. Connecting port 2
alone leaves the game in single-player mode: two players are chosen in the menu.

Sources: [SDL_GameControllerDB](https://github.com/mdqinc/SDL_GameControllerDB)
(community mappings used by SDL), [SDL forum report on DragonRise layouts](https://discourse.libsdl.org/t/duplicated-conflicting-guids-for-the-dragonrise-pc-twin-shock-controllers/24112),
USB HID Usage Tables 1.4 (usage page 0x01, usages 0x04 Joystick, 0x05 Game
Pad and 0x08 Multi-axis Controller).
