# The Playthings

Explore **Dwarf Fortress Classic** in first-person ASCII. Look down a corridor, open a door, or peer over a ledge without leaving Adventure Mode. Turning the camera costs no game time.

![A brass-trimmed door in the first-person view with the Classic HUD](docs/screenshots/gate.png)

## Installation

**Linux x86-64 · Dwarf Fortress Classic 53.17 · DFHack 53.17-r1**

1. Close the game. Extract [DFHack 53.17-r1 for Linux](https://github.com/DFHack/dfhack/releases/download/53.17-r1/dfhack-53.17-r1-Linux-64bit.tar.bz2) into your Classic game directory, alongside `dwarfort`.
2. Download [`fpp.plug.so`](https://github.com/benwys/The-Playthings/releases/download/v0.1.0/fpp.plug.so) and put it in `hack/plugins/` inside that directory.
3. Launch `./dfhack` from the game directory. Use the default 8 × 12 font in a **1024 × 768** or **1200 × 800** window.
4. Load an adventurer, close any menus, and enter `fpp toggle` in the DFHack console.

## Controls

| Input | Action |
| --- | --- |
| Ctrl + Shift + ← / → | Turn 15° |
| Ctrl + Shift + ↑ / ↓ | Look up or down 5° |
| Arrow keys or numpad | Move relative to the camera |
| `fpp toggle` | Switch between first-person view and the map |
| `fpp status` | Check why the map is still visible |

Menus use the native interface. **Creatures and items are only visible on the native map.** Switch back before combat. To uninstall, close the game and remove `hack/plugins/fpp.plug.so`.

| Through the doorway | Along the corridor |
| --- | --- |
| ![Open doorway showing the ground beyond](docs/screenshots/doorway.png) | ![Stone wall and shaded bank beside the path](docs/screenshots/corridor.png) |

[Releases and checksums](https://github.com/benwys/The-Playthings/releases) · [Build from source](docs/building.md) · [Third-party notices](THIRD_PARTY_NOTICES.txt)
