# Changelog

## 0.39.6 (2026-12-29)

Major wheel, force feedback, driving telemetry, cockpit camera, compatibility and disk-usage update (live-tested on a Logitech G923 PlayStation + Driving Force Shifter).

**Wheel, pedals, shifter, FFB, TrueForce & RPM shift lights**
- Native physics-synchronous tyre-model force feedback (`ffb_model=tyre` with automatic `classic` fallback): self-aligning torque from live front tyre forces, understeer lightening past peak slip, soft-lock endstop wall + directional damper, highway wobble damper, heavier engine-off steering, road-surface textures (asphalt, kerb, gravel, dirt, grass, sand, snow/ice) and FL/FR suspension kerb kicks.
- Direct 1:1 steering override (`direct_steer=1`), 1:1 cockpit steering wheel animation (`cabin_anim=1`), and full 900° 1:1 default rotation (`turn=900`, `steer_deadzone`, `steer_linearity`).
- Direct G923 USB HID TrueForce stream (`enable-wheel-trueforce`) carries both steering force and TrueForce haptics at 500 Hz without requiring G HUB, guarded by `ForceGuard` (30% starter gain, 3 s runaway cut, 150 ms pause/menu fade-out).
- Working **G923 / G29 / G27 RPM shift-light LEDs** over HID (`0xF8 0x12`), lighting progressively from 62%–96% redline and flashing at ≥ 96% (`shift_leds=1`).
- Progressive default pedal travel curves (`throttle_gamma=2.2`, `brake_gamma=1.4`, `clutch_gamma=1.0`), per-pedal deadzone/saturation calibration, custom `.lut` FFB linearization (`lut=wheel.lut`), and independent secondary USB shifter/handbrake device (`aux_device`, `aux_handbrake`, `aux_gears`, `aux_reverse`).
- Fixed manual Reverse + clutch + anti-stall: stops Reverse ↔ 1st rapid cycling with clutch held, drives backwards cleanly on the gas pedal in manual Reverse, and uses physical wheel throttle for anti-stall.
- Full regular-game & **ESC Pause Menu** wheel navigation on the 500 Hz wheel thread (works even while game scripts pause), `R3 + D-pad` driving layer, paddle auto-arming manual mode, and intentional `R3 + Share`-only F4 Shop opening.

**Gearbox, drivetrain & performance**
- Crisp automatic-mode upshift assist (`auto_upshift_pct=98`, `0` to disable): prevents stock automatic from lingering ~700 ms past redline under throttle while leaving manual mode untouched.
- Opt-in `wheel.txt` drivetrain & audio extras (all `0`/off by default, EV-excluded where appropriate): `two_step_rpm` launch limiter, `brake_tcs`, `engine_brake` compression braking, `active_awd` centre split, `exhaust_pops` (overrun/shift/2-step), and repairable `overrev_wear` (unrestricted downshifts preserved).
- Performance timer: automatic standing (`0–60/100`, `0–100/200`, `1/4 mile` + trap), rolling (`60–100/100–200`), and braking (`60–0/100–0`) runs with sub-frame interpolation, CSV logging, and opt-in `perf.txt` `clear_traffic=1`.

**Dashboard, telemetry HUD & cameras**
- Added live **Telemetry HUD Page** (`N` or `R3 + D-pad Left` cycles `full → small → telemetry → off`) showing FL/FR/RL/RR load, slip, temperature, surface, wear, pedals, steering, G-forces, fuel litres, and perf traps; plus road surface badge & tyre thermal rim tint on the standard dashboard (read-only display).
- Optional SimHub / Codemasters 280-byte UDP telemetry output (`telemetry_udp_port=20777`).
- Per-car saved cockpit seats (`seats-v1.txt`, Numpad `1–9`/`5`/`+`/`-`), adjustable cockpit FOV (`45–110°`), steering look-ahead, and momentary look-behind.
- Fixed Motorsport drive-camera minimap rotation (converted `GET_ENTITY_ROTATION` radians to whole degrees so the minimap rotates with the car instead of staying locked north-up).

**Compatibility & minimal disk usage**
- Full coexistence with Villain-FPV: accepts its entry hooks on gearbox update (`+0x05199c60`) and brake pass (`+0x05192470`), and yields gracefully on shared steering/cabin-anim hooks (`+0x5135ca0` and cabin callsites). *(Turn off Villain-FPV's manual transmission when using Motorsport's.)*
- All heavy per-session trace `.csv` logs are now **off by default** (opt in via `enable-trace-logs`), keeping `plugins\larp-motorsport\` tiny while preserving all saves (`garage-v1.txt`, `odometer-v1.txt`, `seats-v1.txt`) and live single-file `*-status.txt` readouts.

## 0.38.0 (2026-12-29)

Controller support.

- The gearbox, clutch, driving cameras and dashboard now have controller buttons. With manual on, **B** shifts up, **X** shifts down and **LB** is the clutch. Hold the **right stick** in and press the D-pad for manual or automatic (up), the camera (right), the dashboard (left) and mph or km/h (down).
- The tuning shop now opens with the **right stick** held and **View**. It was LB + RB + View, which opens LARP's own settings.
- Fixed: in the tuning shop only the sticks did anything. The D-pad and buttons now work.
- Fixed: the shop's bumpers also holstered and fired the weapon. The game's holster and fire actions are now switched off while the shop uses them.
- Someone playing on the keyboard keeps all of the game's own controls.

Tried with a DualSense only. Shifting with B and X has not been confirmed.

## 0.37.1 (2026-12-27)

- Fixed: the mod switched itself off on LarpMoreBetter's native build ("title fingerprint mismatch"). A failed check now logs what differs. Not yet confirmed in LarpMoreBetter.

## 0.37.0 (2026-12-27)

First public release: manual gearbox and clutch, tuning shop with setup sheets, dashboard, driving cameras, procedural engine sound and wheel support.
