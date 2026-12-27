# Wheel, pedals, shifter, force feedback and TrueForce

Written for the Logitech G923 for PlayStation and PC with the Driving Force Shifter. Other DirectInput wheels work through `wheel.txt`.

> **Little of this has been tried by hand.** On a G923, the wheel is detected and read, and steering turns a parked car's wheels the right way. Pedals, shifter, buttons, force feedback and TrueForce have only automated tests behind them.

## Switches

All three are **off** in the release. They are empty files in `plugins\larp-motorsport\`, and work while the game runs.

| File | Turns on |
|---|---|
| `enable-experimental-wheel` | Steering, pedals, shifter, paddles |
| `enable-wheel-ffb` | Force feedback |
| `enable-wheel-trueforce` | TrueForce vibration (needs `enable-wheel-ffb`) |

## First use

1. Create `enable-experimental-wheel`, sit in a parked car and turn the wheel.
2. Try the pedals and buttons on a quiet road.
3. Then create `enable-wheel-ffb` with **your hands lightly on the wheel**. It should pull back towards straight. If it pulls **away** from straight, let go and delete the file.
4. Only then try `enable-wheel-trueforce`.

## Controls

- The wheel takes the car when you turn it or press a pedal. **W, A, S, D or Space** gives it back to the keyboard.
- Right paddle up, left paddle down, in manual (**F2**, or the wheel's **Share** button).
- **H-shifter:** moving into a gear turns manual on. A gear goes in only with the clutch pedal down, reverse only when standing still. Only the gears the car has go in. It stops at 6th; for a 7th, go to neutral and use the paddle.
- With manual off, holding the brake at a stop reverses.
- **Circle** is the handbrake.
- Cars, bikes and quads only, and only while the game is in front with no mod menu open.

## Settings: wheel.txt

In `plugins\larp-motorsport\`, read when the wheel is opened. A G923 needs none of it.

```
turn=540        # degrees of rotation for full lock
ffb=30          # force, percent
trueforce=40    # vibration, percent
cylinders=8     # for the engine's vibration
ffb_sign=1      # -1 if the wheel pushes the wrong way
```

## Another wheel

Run `motorsport-tools\wheel-probe.exe learn <path to wheel.txt>` from the release and answer its questions. TrueForce is Logitech only.

`wheel-status.txt` in the mod's folder shows what the mod sees, and why the car is not being driven (`held=`).

## Safety

- Force stops within 150 ms of the game's scripts stopping (pause, menu, freeze).
- Strength starts at 30%.
- A wheel that accelerates the way it is being pushed, which a wrong `ffb_sign` causes, is cut for 3 seconds.
- Close G HUB before using TrueForce: two programs writing to it at once corrupt it.
