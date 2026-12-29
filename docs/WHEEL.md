# Wheel, pedals, shifter, force feedback, TrueForce and shift lights

Live-tested on a **Logitech G923 (PlayStation/PC, USB `046D:C266`)** with the Driving Force Shifter. Other DirectInput wheels work through `wheel.txt`.

## Switches

All three are **off** in the release. They are empty files in `plugins\larp-motorsport\`, and work while the game runs.

| File | Turns on |
|---|---|
| `enable-experimental-wheel` | Steering (900° 1:1), pedals, shifter, paddles, menu buttons, RPM shift lights |
| `enable-wheel-ffb` | Native physics-synchronous tyre force feedback |
| `enable-wheel-trueforce` | Direct G923 HID TrueForce stream (carries both torque and haptics without G HUB; needs `enable-wheel-ffb`) |

## First use

1. Create `enable-experimental-wheel`, sit in a parked car and turn the wheel.
2. Try the pedals, paddles, shifter and buttons on a quiet road.
3. Then create `enable-wheel-ffb` (and `enable-wheel-trueforce` on a G923 without G HUB) with **your hands lightly on the wheel**. It should pull back towards straight. If it pulls **away** from straight, let go and set `ffb_sign=-1` in `wheel.txt` (or delete the switch).

## Controls (Logitech G923 PlayStation layout)

- **Driving takeover:** Turning the wheel or pressing a pedal takes the car. **W, A, S, D or Space** on the keyboard gives it back.
- **Regular menus & ESC Pause Menu:** When no mod menu is open, the 500 Hz wheel thread bridges wheel buttons into regular game controls (keeps working even while paused): **Options** opens/closes the ESC Pause Menu, **D-pad** navigates, **Cross** confirms, **Circle** cancels/backs out, **Square** handbrake/jump, **Triangle** enter/exit vehicle, **Share** View/camera, **L2/R2** zoom/pages, **L3** horn/crouch, and while paused/on foot **L1/R1 paddles** switch pause-menu tabs and **R3** acts as RS.
- **Paddles (while driving):** Right paddle (R1) shifts up, left paddle (L1) shifts down. Pulling a paddle in automatic turns manual on and shifts.
- **F4 Tuning Shop:** Press **R3 + Share** (or set an explicit `shop=` button in `wheel.txt`) to open/close F4 Shop. Inside the shop: **D-pad** moves, **Cross** (or Red Dial Enter) selects, **Circle** backs out, **Square** removes, **Triangle** extra, **L1/R1 paddles** switch tabs, **L2/R2** switch setup sheets, **R3** cycles camera, and **Options / R3 + Share** closes it.
- **Driving layer (`R3 + D-pad`):** Hold **R3** + **D-pad Up** (manual/auto), **Right** (driving cameras), **Left** (dashboard/telemetry HUD), **Down** (mph/km/h).
- **H-shifter:** Moving into a gear turns manual on. A gear goes in with the clutch down (~78%+), reverse when stopped (`<= 0.8 m/s`). Neutral lets the engine rev freely. In manual Reverse, the gas pedal drives backwards and the brake slows down. Only gears the car has go in; for 7th+, move to neutral and use the paddle.
- **Square** is the handbrake while driving (configurable via `handbrake=`).
- **RPM shift lights:** G923 PS / G29 / G27 LEDs light progressively from 62% to 96% redline and flash at ≥ 96% (`shift_leds=1`).

## Settings: `wheel.txt`

In `plugins\larp-motorsport\`, read when the wheel is opened. A G923 needs none of it. Buttons count from 1.

```
turn=900              # degrees of wheel rotation for full lock in cars (900 = 1:1)
bike_turn=180         # degrees for full lock on bikes/quads
steer_deadzone=0.01   # steering deadzone (0.0-0.25)
steer_linearity=1.0   # steering curve exponent (0.5-2.0)
throttle_gamma=2.2    # progressive gas curve (0.5-4.0)
brake_gamma=1.4       # progressive brake curve (0.5-4.0)
clutch_gamma=1.0      # clutch curve (0.5-4.0)
throttle_deadzone=0.02 # release deadzone (0.0-0.45); also brake_deadzone / clutch_deadzone
throttle_max=0.98     # top saturation (0.55-1.0); also brake_max / clutch_max
ffb=30                # force feedback strength, percent
trueforce=40          # TrueForce vibration strength, percent
ffb_sign=1            # -1 if the wheel pushes the wrong way
ffb_model=tyre        # tyre (native physics SAT with classic fallback) or classic
direct_steer=1        # 1:1 native steering override while wheel drives (0 to disable)
cabin_anim=1          # 1:1 cockpit steering wheel angle while wheel drives (0 to disable)
wobble_damper=35      # highway viscous wobble damper, percent (0-100)
road_detail=60        # surface texture and kerb kick, percent (0-100)
lut=wheel.lut         # optional WheelCheck/Assetto Corsa in|out FFB linearization LUT
shift_leds=1          # Logitech G25/G27/G29/G923 PS RPM shift lights (1 on, 0 off)
auto_upshift_pct=98   # crisp auto-mode redline upshift % (80-100; 0 off)
aux_device=1234:5678  # optional secondary USB shifter/handbrake VID:PID
aux_handbrake=y inverted
aux_gears=1 2 3 4 5 6
aux_reverse=7
two_step_rpm=0        # optional two-step launch limiter RPM (0 off)
brake_tcs=0           # optional per-wheel brake traction control (0-10; 0 off)
engine_brake=0        # optional off-throttle compression braking % (0-100; 0 off)
active_awd=0          # optional adaptive AWD centre split % (0-100; 0 off)
exhaust_pops=0        # optional exhaust overrun/shift/2-step pops (0-3; EV-excluded)
overrev_wear=0        # optional repairable mechanical over-rev wear % (0-100; EV-excluded)
telemetry_udp_port=0  # optional SimHub / Codemasters UDP port (20777 standard; 0 off)
cylinders=8           # for TrueForce engine vibration
```

## Another wheel

Run `motorsport-tools\wheel-probe.exe learn <path to wheel.txt>` from the release and answer its questions. TrueForce and shift lights are Logitech only.

`wheel-status.txt` in the mod's folder shows what the mod sees and why the car is held back (`held=`).

## Safety

- Force stops within 150 ms of the game's scripts stopping (pause, menu, freeze) and on unload.
- Strength starts at 30%.
- `ForceGuard` cuts torque for 3 seconds if a wheel accelerates in the direction it is pushed (`runaway_cuts` in `wheel-status.txt`).
- Close G HUB before using TrueForce: two programs writing the stream at once corrupt it.
