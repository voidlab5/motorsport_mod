# Procedural engine sound

The mod makes the player's engine sound live from revs and throttle. It plays no recordings. While it plays, the game's own engine sound of **that one car** is quiet; traffic, tyres, wind, horn, starter and crashes stay the game's.

## On and off

| What | How |
|---|---|
| Turn it on | Create the empty file `plugins\larp-motorsport\enable-engine-audio` |
| Turn it off | Delete that file |
| Compare while driving | **F12** switches between the mod's sound and the game's. To use another key, put `f1` to `f4` in `engine-sound-key.txt` |
| Volume | A number from 0 to 100 in `engine-audio-volume.txt`. 50 without the file; ten steps are 4 dB |

Leaving the car gives the game's sound back.

## What it models

- **Cylinders:** one to sixteen, each firing at its real crank angle, even or uneven.
- **Exhaust:** a pipe per cylinder into a collector, silencer and tailpipe per bank. Waves travel both ways and reflect at junctions, valves and open ends. The tailpipes are the ones the car shows, so another exhaust from the shop changes the sound.
- **Intake:** a runner per cylinder into a plenum, or a throttle per cylinder.
- **Idle:** a big cam gives an uneven idle.
- **Backfires:** timed to the game's own exhaust flames.
- **Turbo and supercharger:** whistle, blow-off or surge on lift, supercharger whine.

There are 32 engines, matched to 214 of 222 road vehicles, bikes included. To change which engine a car gets, edit its line in `src/audio/car_engines.hpp` and build.

It is a simplified acoustic model: firing orders are real, pipe lengths and levels are estimates. It does not predict a particular car's measured sound.

## Limits

- Only stereo output at 44.1 or 48 kHz; on anything else you keep the game's sound.
- The game's volume settings do not affect it.
- No camera or tunnel effects yet.
- Bikes have not been checked.
- Electric cars, boats, aircraft and trains keep the game's sound.

## Try the engines without the game

Build with `-DMOTORSPORT_AUDIO_ONLY=ON` (see [building](BUILDING.md)) and run `engine-audio-live.exe`.

| Key | Does |
|---|---|
| **Q** / **E** | Previous / next engine |
| **W** | Rev |
| **G** | In gear: the engine has a car to pull |
| **X** | Straight pipe |
| **C** | Sit in the cabin |
| **T** | Echo: field, street, tunnel |
| **R**, then left / right | Hold a cruising speed and change the tailpipe length |
| **Space** / **S** | Cut the power / stop or restart |
| Up / down, **M**, **Esc** | Volume, mute, close |
