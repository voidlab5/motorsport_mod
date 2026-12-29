<p align="center">
  <img src="images/banner.jpg" alt="Motorsport Mod" width="100%">
</p>

# Motorsport Mod

A driving and tuning mod for game version **1.0.2.1** run through LARP or a related launcher, loaded by [VISE](https://github.com/letilav0/VISE). It adds a manual gearbox with a clutch, a tuning shop with setup sheets, its own dashboard and driving cameras, a procedural engine sound, and wheel support.

**It is work in progress.** A lot of it has been checked only on a parked car or by automated tests. Read [Known gaps and bugs](#known-gaps-and-bugs) first, and back up your save: parts can cost in-game money.

If you enjoy it, you can [**buy me a coffee**](https://buymeacoffee.com/nimrodd).

Maintainer: BebopScylla#6755 on Fluxer.

## Screenshots

| | |
|---|---|
| ![Tuning shop](images/shop.jpg) Tuning shop | ![Engine parts](images/engine.jpg) Engine parts, with the change in figures |
| ![Turbo kits](images/turbo.jpg) Turbo kits and supercharger | ![Paint](images/paint.jpg) Paint, tried on before buying |
| ![Gear ratios](images/gearbox.jpg) Gear ratios and speed graph | ![Suspension](images/suspension.jpg) Suspension setup |

![Dashboard](images/dashboard.jpg)
The dashboard.

## Features

**Gearbox and clutch**
- Manual or automatic, switched with one key
- Clutch with a bite range, pulling away and stalling
- Quicker upshift timing than the game's own, plus crisp automatic redline upshifts (`auto_upshift_pct`)
- Opt-in two-step launch limiter, brake-based TCS, compression braking, active AWD split, exhaust overrun pops and over-rev wear (`wheel.txt`)

**Tuning shop** (replaces the game's mod shop menu, and opens anywhere while parked)
- Engine, intake, exhaust, turbo, supercharger and nitrous parts \*
- Flywheel, clutch and propeller shaft \*, limited slip, centre differential, close-ratio gearbox
- Suspension kits \*, brake balance, nine tyre grades plus two super soft, downforce, weight reduction and ballast \*
- Performance points, power, torque, weight and top speed, before and after each part
- Paint, wheels and body parts, repair and wash

**Setup sheets** (three per car)
- Gear ratios with a graph, differential, suspension, steering angle, brakes, tyres, downforce, ballast, power limiter
- Traction control, stability management, anti-lock, tyre wear and fuel use

**Driving**
- Dashboard with revs, speed, gear, shift lights, road surface badge, tyre heat, fuel, nitrous and boost, g meter, odometer, performance timer (0–100, 1/4 mile, braking) and a live **Telemetry HUD page**
- Optional SimHub / Codemasters UDP telemetry stream (`telemetry_udp_port=20777`)
- Chase, cockpit (with per-car Numpad seat & FOV saving, steering look-ahead and look-behind), bonnet and bumper cameras with rotating player-up minimap
- [Controller buttons](#driving-with-a-controller) for the gearbox, cameras, dashboard and shop
- [Procedural engine sound](docs/ENGINE_AUDIO.md): 32 engines made live, no recordings
- [Wheel, pedals and H-shifter](docs/WHEEL.md), with native tyre force feedback, TrueForce and G923/G29/G27 RPM shift lights

\* Uses the tables in `data/`. See [the figure files](#the-figure-files).

## Requirements

- The game, **version 1.0.2.1**, which you supply. The mod stays off on any other version.
- [VISE](https://github.com/letilav0/VISE) 0.9.1 installed for your launcher
- One of these launchers:

| Launcher | Status |
|---|---|
| [LARP](https://git.larpcity.xyz/larpcity/larp/releases) v1.4-rc.3, with the optional [patch](larp-patch/) | What the mod is developed and played on |
| LARP, official build | Supported in the code, **not yet run** |
| [LarpMoreBetter](https://git.gtahub.st/larp-more-better/larp-more-better) | 0.37.1 fixes the mod staying off on its native build, **not yet confirmed there** |
| [Vodka Continued](https://git.gtahub.st/ClemEsBot1/vodka-continued) | Should work, **not yet run** |

Reports from the three untried ones are very welcome.

## Install

1. Install VISE and check that the game starts with it.
2. Download [the release zip](releases/motorsport-mod-v0.39.6.zip). What changed is in the [changelog](CHANGELOG.md).
3. Extract it into the folder that holds your launcher's game program and VISE. For LARP that is `bin`, where `larp.exe` is.

You should end up with `plugins\larp-motorsport.asi`, `plugins\larp-motorsport\` and `scripts\motorsport\`. Sit in a parked car and press **F4**.

To remove it, delete those three.

## Keys

### Driving

| Key | Does |
|---|---|
| **F2** | Manual / automatic |
| **;** | Shift up (manual) |
| **'** | Shift down (manual). From 1st at a stop: reverse |
| **Left Alt** (hold) | Clutch |
| **F4** | Open or close the tuning shop, in a parked car |
| **N** | Dashboard: full, small, telemetry, off |
| **Shift+N** | mph / km/h |
| **C** | Driving camera: chase, cockpit, bonnet, bumper |
| **Numpad 1–9 / 5 / + / -** | Adjust & save per-car cockpit seat position, tilt, reset and FOV (`45–110°`) |
| **Down arrow** | Back to the game's cameras |
| **F12** | Mod engine sound / game engine sound |
| **G** with **W** held fully | Nitrous (the game's own control) |

### Driving with a controller

At the wheel. "Right stick" means the stick pushed in until it clicks:

| Pad | Does |
|---|---|
| **B** | Shift up (manual) |
| **X** | Shift down (manual). From 1st at a stop: reverse |
| **LB** (hold) | Clutch (manual) |
| **Right stick** (hold) + **D-pad up** | Manual / automatic |
| **Right stick** (hold) + **D-pad right** | Driving camera: chase, cockpit, bonnet, bumper, then the game's own |
| **Right stick** (hold) + **D-pad left** | Dashboard: full, small, telemetry, off |
| **Right stick** (hold) + **D-pad down** | mph / km/h |
| **Right stick** (hold) + **View** | Tuning shop, in a parked car |

On a PlayStation pad, B is Circle, X is Square, LB is L1 and View is Create.

While manual is on, the game's own actions on B, X and LB (headlights, melee, aiming and holster) are off. RB is never taken. Someone using the keyboard keeps everything: the pad counts only once it is used with no key or mouse button down.

### Changing keys

Some keys can be changed with a one-line text file in `plugins\larp-motorsport\`:

| File | Takes |
|---|---|
| `manual-key.txt` | `f1` to `f4`, or `f12` |
| `setup-key.txt` (tuning shop) | a function key; avoid `f5` to `f11`, which LARP uses |
| `engine-sound-key.txt` | `f1` to `f4`, or `f12` |
| `clutch-key.txt` | a letter, a digit, `lshift`, `rshift`, `lctrl`, `rctrl` or `ralt` |
| `hud-key.txt` (dashboard) | a letter or a digit |

`;` and `'` are fixed, and so are the controller's buttons. Keep your launcher's own menu key off F2, F4 and F12.

### In the tuning shop

| Keyboard | Pad | Does |
|---|---|---|
| **F4** | **Right stick button** (hold) + **View** | Open (**F4** also closes) |
| Arrows | D-pad | Move; change a setting |
| **Enter** | A | Open, buy, fit |
| **Backspace** or **Esc** | B | Back, leave |
| **Space** | X | Take a part off; reset one setting |
| **F** | Y | More figures; reset all settings |
| **Q** / **E** | LB / RB | Previous / next tab; paint type on the colour pages |
| **PgUp** / **PgDn** | LT / RT | Setup sheet A, B, C |
| **C** | R3 | Camera view. On the Transmission page: manual / automatic |

The menu has no mouse support.

### Wheel

| Control | Does |
|---|---|
| Turn the wheel or press a pedal | The wheel takes the car (900° 1:1 default) |
| **W A S D** or **Space** | The keyboard takes it back |
| Right / left paddle | Shift up / down (auto-arms manual; tabs in menus) |
| **R3 + D-pad** | Manual (up), cameras (right), dashboard (left), mph/km/h (down) |
| **R3 + Share** | Open / close tuning shop (F4) |
| **Options / D-pad / Cross / Circle** | Regular GTA menus and ESC Pause Menu navigation |
| **Square** | Handbrake |
| H-shifter | Gears, with the clutch down. Turns manual on |

Button names are the Logitech G923 PlayStation's. For other wheels, FFB, TrueForce, shift lights and `wheel.txt` options see [wheel support](docs/WHEEL.md).

## Turning things on and off

Each feature has a switch: an **empty file** in `plugins\larp-motorsport\`. Delete it to turn the feature off, create it to turn it on. Most work while the game runs.

| File | Feature |
|---|---|
| `enable-diagnostics` | **The whole mod.** Without it nothing loads |
| `enable-engine-audio` | **Procedural engine sound** |
| `enable-experimental-manual` and `enable-manual-writes` | Manual gearbox and gear ratios (both needed) |
| `enable-experimental-clutch`, `-ref-launch`, `-shift-timing` | Clutch, gentle automatic pull-away, quicker upshifts |
| `enable-experimental-shop-ui`, `-gtauto`, `-money` | Tuning shop; paint and body parts; parts cost money |
| `enable-experimental-hud`, `-cameras` | Dashboard; driving cameras |
| `enable-experimental-pad` | The controller's driving buttons |
| `enable-experimental-engine`, `-drivetrain`, `-weight`, `-native-parts`, `-figures` | Engine, drivetrain and weight parts; matching visual parts; performance points |
| `enable-experimental-differential`, `-centre`, `-suspension`, `-alignment`, `-brakes`, `-tyres`, `-aero`, `-aids` | The matching setup pages |
| `enable-experimental-wheel` | Wheel, pedals, shifter and RPM shift lights. **Off in the release** |
| `enable-wheel-ffb`, `enable-wheel-trueforce` | Native tyre force feedback and TrueForce. **Off in the release** |
| `enable-trace-logs` | Per-session diagnostic `.csv` traces. **Off in the release** (keeps folder minimal) |

A name starting with `-` means `enable-experimental-` followed by it.

### The engine sound

Turn it on or off for good with `enable-engine-audio`. While driving, **F12** switches between the mod's sound and the game's. Volume is a number from 0 to 100 in `engine-audio-volume.txt` (50 without the file). More in [engine sound](docs/ENGINE_AUDIO.md).

## The figure files

Some parts take their torque, weight and price figures from another racing game I used as a reference. They are `ref-parts.txt`, `ref-drivetrain.txt`, `ref-weight.txt`, `ref-suspension.txt` and `ref-prices.txt`, with `car-values.txt`, the car prices that some charges are worked out from. All are in [`data/`](data/), and the release zip puts them in `plugins\larp-motorsport\`.

If you build the mod yourself, copy everything in `data/` there. Without the tables the engine, turbo, nitrous, flywheel, clutch, propeller shaft, weight and smaller suspension parts do not appear, and nothing is charged.

## Known gaps and bugs

**Not tried**
- Controller support with anything but a DualSense.
- Official LARP, LarpMoreBetter and Vodka Continued.
- Wheels other than the Logitech G923 PlayStation + Driving Force Shifter (other DirectInput wheels are supported via `wheel.txt` / `wheel-probe.exe`). The H-shifter stops at 6th; use paddles from neutral for 7th+.
- Driven little or not at all: flywheel, clutch and shaft parts, downforce, centre differential, tyre wear and fuel use under load, suspension kits, toe and steering angle.
- The top speed shown is a calculation, not checked against driving.

**Missing**
- Restore Finish, and the unregistered-car warning.
- The storage row on the car card, decal pictures, and some upholstery colours that have no name.
- Tuning parts for motorcycles (paint and body parts work).
- No sound for boats, aircraft, trains or electric cars. Gear clunks of the game's engine sound go quiet with it.

**Bugs and quirks**
- Without the LARP patch the mod cannot keep its keys from the launcher: anything your launcher also binds to them happens too.
- Paint swatches are drawn as flat colours until you generate them (see [building](docs/BUILDING.md#paint-swatches)).
- After the mod is reloaded in a running game, the shop's stat bars are empty until you re-enter the shop.
- The mod's engine sound ignores the game's volume settings, needs stereo output at 44.1 or 48 kHz, and is darker than the game's in some cars.
- When running alongside **Villain-FPV**, turn off Villain-FPV's manual transmission so the two gearboxes do not fight over gears.
- LARP's **F5** (on foot) and **F11** (analog keys) can make driving keys seem dead. That is the launcher, not the mod.

## Building from source

See [building](docs/BUILDING.md).

## License

Copyright (C) 2026 voidlab5. The mod's code is free software under the GNU General Public License, version 3 or any later version; see [LICENSE](LICENSE). It comes with no warranty. The license does not cover the part figures and prices in `data/` or the pictures of the game.

## Credits

- [VISE](https://github.com/letilav0/VISE) by letilav0 (MIT), the loader and SDK, including its list of actions to block while a menu is open
- [GTA6Wheel](https://github.com/benzobak83/GTA6Wheel) (MIT), where the way to send wheel input to the game was learned; no code copied
- [logitech-trueforce-linux-driver](https://github.com/mescon/logitech-trueforce-linux-driver), whose documentation of TrueForce this follows
- LARP, which the optional patch changes

Not affiliated with or endorsed by Rockstar Games, Take-Two, Sony, Logitech or any car or tyre maker. No game files are included; there are tables of part figures and prices taken from another racing game, and of car names and prices taken from this one.

---

[Buy me a coffee](https://buymeacoffee.com/nimrodd)
