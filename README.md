# groove-tweaks

> **Made with AI.** All the technical work in this repository was done by Claude, Anthropic's AI assistant: the
> reverse engineering, the code and the documentation. We worked on the live game together: I tested every step and
> decided how it had to turn out, and the result is what I was after. I did not review the code in detail; I am a
> programmer, but not a specialist in low-level/x86 or game modding. That is why I left everything needed to check,
> rebuild or improve the work here, in case someone with that experience wants to review it or take it further.

**English** · [Español](README.es.md)

**groove-tweaks** makes **The Emperor's New Groove** (PC, 2001, Disney Interactive / Argonaut) smooth at high frame
rates and fits it to any screen, from 4:3 to 32:9.

## What it does

### Smooth motion at any frame rate

The game runs its logic at 30 steps per second, and its movement is tied to that: unlocking the frame rate makes the
whole game run faster. The mod keeps the logic at 30 and draws extra frames in between, blending the previous and the
current step (interpolation). The game plays exactly as before, but moves at your screen's rate.

Blended: characters and objects (position, turn, size, animation), the camera, particles, the HUD and texts, the
title screen, the options and load/save screens, and the level select map.

- Any rate from 30 to 360. Use your screen's refresh rate; a multiple of 30 (60, 90, 120, 180, 240) moves the most
  evenly. Other rates (75, 100, 144, 165) work too, a little less evenly.
- Tested at 120 fps on a 120 Hz screen.
- The pause menu stays at 30 on purpose: the game is stopped there and has nothing to blend, and drawing it several
  times per step made its letters shake.

### Wide screens

The game has no wide-screen support: whatever the resolution, it draws a 4:3 picture stretched to the screen.

| Problem | With groove-tweaks |
|---|---|
| 3D view stretched on wide screens | The original view in height, more to the sides (Hor+) |
| HUD, texts, dialog box, menus stretched | Their own shape, laid out as in 4:3 |
| Smoke, splashes, stars and other effects stretched | Their own shape |
| Level select map and pause pictures stretched | Their own shape |
| Title, options and load/save screens: their scenery ends past the 4:3 edges and shows black sides | The camera comes closer just enough to hide them; adjustable in the menu |

Tested at 3840x1080 (32:9) and 1440x1080 (4:3). The resolution is chosen in the game's own Options menu, which lists
every resolution the system offers. Changing it applies at once, without restarting.

Some 2D pictures were drawn only as wide as a 4:3 screen shows, so on very wide screens they end before the screen
edge. That is how the game was made.

### Menu

The options are in the **game's own menus**: **Groove Tweaks** in the pause menu (in a level) and in the title screen
Options. In a level, the pause menu also gets **Salir al escritorio** (quit to desktop).

| Option | What it does |
|---|---|
| Interpolación | Frame rate: Nativo (the original 30) or 60 to 360. |
| Proporción | Screen shape: Automática (from the resolution), Original 4:3 (stretched, as without the mod), 16:10, 16:9, 21:9 or 32:9. Choosing a resolution in the game's menu sets it back to Automática. |
| Campo de visión | Field of view, 0.50 to 2.00. 1.00 is the original view. |
| Configuración de cámara y FOV de los menús | Zoom and camera height of the title, options and load/save screens. Each one shows its default for your screen as "(por defecto)"; accept sets it back. |

Left and right change the value. **Every change applies at once and is saved to the `.ini`**, and an edit to the
`.ini` shows in the menu at once. The menu texts are in Spanish for now (see [Supported version](#supported-version)).

## Supported version

The game was only sold on CD, in regional editions, and is not sold digitally today. groove-tweaks is made for the
**Spanish edition** ("Juego de acción El Emperador y sus locuras"):

| | |
|---|---|
| File | `groove.exe`, 1,642,496 bytes |
| SHA-256 | `3b79cf09056896de49b47d41aed58d73dfaab6df9cf8f53ef7b5b89e8b35e11c` |
| Build date | 2001-03-01 |

Other editions (the US one, the other European ones) have a different `groove.exe`, so the mod does not work with them
yet. Supporting them is planned. Each fix checks the game's code before touching it, and leaves the game alone when it
does not match, so on another edition the mod does nothing instead of breaking the game; the log says what it could
not apply.

## Installation

Download `GrooveTweaks-1.0.zip` from the [latest release](https://github.com/MathiusSolis/groove-tweaks/releases/latest).
You can also build it yourself (see [Building from source](#building-from-source)).

Requirements:
- The Spanish CD edition, installed (see [Supported version](#supported-version)).
- An ASI loader, not included in the zip: [Ultimate ASI Loader](https://github.com/ThirteenAG/Ultimate-ASI-Loader/releases/latest),
  the 32-bit build ([direct download](https://github.com/ThirteenAG/Ultimate-ASI-Loader/releases/latest/download/Ultimate-ASI-Loader.zip)).
  Rename its `dinput8.dll` to **`winmm.dll`** (the game loads `winmm.dll`, not DirectInput 8).

Steps:
1. Copy `winmm.dll`, `GrooveTweaks.asi` and `GrooveTweaks.ini` into the game folder, next to `groove.exe`.
2. **Linux (Wine, Proton, Lutris):** Wine must use the `winmm.dll` in the folder. In Lutris, add the environment
   variable `WINEDLLOVERRIDES` = `winmm=n,b` in the game's options (System options, Environment variables). With
   Proton from Steam, use the launch option `WINEDLLOVERRIDES="winmm=n,b" %command%`.
3. Start the game. `GrooveTweaks.log` appears next to the `.asi`, for example:
   ```
   GrooveTweaks 1.0.0
   FrameRate = 120 (120 draws per second)
   Render hooked: extra draws by FrameRate
   Projection hooked: 3D view fits the screen
   2D on wide screens: 48 of 48 emitter calls hooked
   3D sprites on wide screens: 2 of 2 sites patched
   Particles on wide screens: 3 of 3 sites patched
   Bitmaps on wide screens: hooked
   Menu: "Groove Tweaks" row added to the pause menu
   Animation blending on
   ```

To uninstall, delete `GrooveTweaks.asi`.

Tested only on **Linux** (CachyOS, Lutris with GE-Proton). On Windows it should work the same, but it has not been
tested. The game runs without extra tools; dgVoodoo2 or similar wrappers are not needed.

The vertical sync is not changed by the mod: it depends on the game, the system and any wrapper you use. With vertical
sync on, set the frame rate to your screen's refresh rate.

The game has not been played from start to finish with the mod yet, so a screen still at 30 fps or a 2D element out
of place may turn up. If you find one, see [Bugs and contributing](#bugs-and-contributing).

## Settings (`GrooveTweaks.ini`)

Everything can also be changed from the in-game menu, and both always match.

```ini
[GrooveTweaks]
FrameRate = 120
Aspect = auto
FOV = 1.0
TitleZoom = auto
TitleHeight = auto
OptionsZoom = auto
OptionsHeight = auto
LoadZoom = auto
LoadHeight = auto
```

| Key | Meaning |
|---|---|
| `FrameRate` | `native` (the original 30, no interpolation) or 30 to 360. |
| `Aspect` | `auto` (from the resolution), `original` (the game's 4:3, stretched), or a shape: `16:10`, `16:9`, `21:9`, `32:9`, any `width:height` or a number such as `2.37`. |
| `FOV` | Field of view multiplier, 0.5 to 2.0. `1.0` = the original view. |
| `TitleZoom`, `OptionsZoom`, `LoadZoom` | Camera zoom of the title, options and load/save screens. `auto` = the default for your screen (none on 4:3), or a number (1 = no zoom). |
| `TitleHeight`, `OptionsHeight`, `LoadHeight` | Camera height of those screens: `auto`, or a number (+ up, - down). |

Choosing a resolution in the game's menu sets `Aspect` and the six screen values back to `auto`.

## Building from source

On Arch / CachyOS:

```sh
sudo pacman -S mingw-w64-gcc python
make          # builds GrooveTweaks.asi
make dist     # dist/GrooveTweaks-1.0.zip: GrooveTweaks.asi, GrooveTweaks.ini, README.md, README.es.md, LICENSE
```

On other systems any i686 MinGW-w64 toolchain works. All of groove-tweaks is in `src/groovetweaks.c`.

## How it works (short version)

- **Interpolation:** the call that draws each frame (0x41D853) is replaced. After each logic step the mod remembers
  the state of every character, the camera, the particles and the 2D layer, and draws several frames that blend the
  previous and the current step, putting back between them what drawing changes (the 2D draw list, its vertex pool,
  some counters). Rigid animation is blended part by part (each frame holds one matrix per model part).
- **Wide screens:** the 3D projection (0x402910) used a fixed 4:3 shape; the replacement keeps the vertical view and
  widens the horizontal one. The 2D is laid out in a 512x240 space and stretched to the screen: after each 2D draw call
  its new items are narrowed towards the screen's centre. Particles and effects read a width factor divided by the
  screen shape.
- **Menu:** the pause menu's input function is wrapped to add the rows; the pages are the game's own menu structures,
  with its font, sounds and controls.

## Bugs and contributing

If you find a bug, something that does not work well or a new problem, open an
[issue](https://github.com/MathiusSolis/groove-tweaks/issues) in this repository. It helps a lot to say:
- where in the game it happens, and when;
- your resolution and frame rate, and whether you play on Windows or Linux;
- whether it also happens without the mod;
- the mod's log file (`GrooveTweaks.log`).

If you want to fix it yourself, pull requests are welcome. The idea is to gather the improvements here, so that they
are useful to everyone.

## Related

Fixes of the same kind for other games:
- LEGO Pirates of the Caribbean: [pirates-tweaks](https://github.com/MathiusSolis/pirates-tweaks).
- LEGO Star Wars: The Complete Saga: [complete-tweaks](https://github.com/MathiusSolis/complete-tweaks).
- LEGO Star Wars II: [trilogy-tweaks](https://github.com/MathiusSolis/trilogy-tweaks).
- LEGO Star Wars (2005): [lsw-tweaks](https://github.com/MathiusSolis/lsw-tweaks).
- LEGO Indiana Jones: The Original Adventures: [indy-tweaks](https://github.com/MathiusSolis/indy-tweaks).
- LEGO Indiana Jones 2: The Adventure Continues: [indy-adventures-tweaks](https://github.com/MathiusSolis/indy-adventures-tweaks).
- LEGO Batman 2: DC Super Heroes: [lego-batman2-tweaks](https://github.com/MathiusSolis/lego-batman2-tweaks).
- The LEGO Movie Videogame: [lego-movie-tweaks](https://github.com/MathiusSolis/lego-movie-tweaks).
- LEGO Jurassic World: [lego-jurassic-world-tweaks](https://github.com/MathiusSolis/lego-jurassic-world-tweaks).
- LEGO Marvel's Avengers: [lego-marvel-avengers-tweaks](https://github.com/MathiusSolis/lego-marvel-avengers-tweaks).
- LEGO Marvel Super Heroes: [lego-marvel-super-heroes-tweaks](https://github.com/MathiusSolis/lego-marvel-super-heroes-tweaks).
- LEGO Harry Potter: Years 5-7: [lego-harry-potter-years-5-7-tweaks](https://github.com/MathiusSolis/lego-harry-potter-years-5-7-tweaks).
- LEGO Harry Potter Collection: [lego-harry-potter-collection-tweaks](https://github.com/MathiusSolis/lego-harry-potter-collection-tweaks).

## Credits

- [Ultimate ASI Loader](https://github.com/ThirteenAG/Ultimate-ASI-Loader) by ThirteenAG.
- Tools: Ghidra, capstone, gdb, GNU binutils / MinGW-w64.

## License

GPL-3.0-only, see [LICENSE](LICENSE). The Emperor's New Groove and the game belong to their respective owners. This
repository contains no game files.
