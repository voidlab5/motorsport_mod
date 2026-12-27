# Building

## You need

- Windows, Visual Studio 2022 or newer with the x64 C++ tools
- CMake 3.24 or newer
- A checkout of [VISE](https://github.com/letilav0/VISE) (only its headers are used)

## Build and test

```powershell
cmake -S . -B build -A x64 -DVISE_ROOT=C:/path/to/VISE
```

```powershell
cmake --build build --config Release
```

```powershell
ctest --test-dir build -C Release
```

The mod is `build\Release\larp-motorsport.asi`. Copy it to your launcher's `plugins` folder. Copy everything in `data/` to `plugins\larp-motorsport\` (car names, part figures and prices), and `ui/motorsport_ui.png` to `scripts\motorsport\`.

For the engine sound alone, without VISE, add `-DMOTORSPORT_AUDIO_ONLY=ON`.

## The menu's pictures

`ui/motorsport_ui.png` is packed from the drawings in `ui/` by `python tools/make_icons.py` (needs Pillow). It goes to `scripts\motorsport\` in the launcher's folder.

## Paint swatches

The shop draws paint as flat colours until you make swatches from your own game. They contain the game's art, so none are included.

```powershell
python tools/shop_swatches.py
```

It needs Python with NumPy and Pillow, Rust (`cargo`, once), and the game running. It currently expects official LARP's layout, with this folder next to LARP's `bin` folder and `game-dir.txt`.

## Where the code is

| Folder | What |
|---|---|
| `src/plugin.cpp` | Start-up and the per-tick loop |
| `src/manual_*` | Gearbox and clutch |
| `src/shop_*`, `src/gt_auto*`, `src/garage.hpp` | Tuning shop, paint and body parts, saved setups |
| `src/hud_*`, `src/drive_camera*` | Dashboard and cameras |
| `src/audio/`, `src/engine_audio.*` | Procedural engine sound |
| `src/wheel*`, `src/trueforce.hpp` | Wheel support |
| `tests/` | Offline tests, no game needed |

Game addresses are for version 1.0.2.1 only. Every hook checks the bytes it expects before it writes.
