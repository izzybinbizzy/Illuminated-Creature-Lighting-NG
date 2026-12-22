# Illuminated - Creature Lighting NG - SKSE plugin

Copyright (C) 2026 izzydoingit. GPL-3.0-or-later, see `LICENSE`.

The plugin of Illuminated - Creature Lighting NG, an all-in-one lighting mod for creatures: no plugin file, no scripts, nothing written into the save.

## What it does

- Creatures glow in their own light: atronachs, wisps, spriggans, ash spawn, chaurus, familiars, the eyes of the undead,
  dwarven machines and the creatures of the mods its creatures files name. Each light rides the creature's own bones.
- The spells creatures use and their explosions are lit through the game's own light records; the creature beams and breaths as rows
  of light along them (the shared StreamRows module); an impact's splash and a hit or enchantment art by a light of ours on it.
- A switch per creature in the menu turns that creature's lights and the lights of the spells it casts off and on (not its spells' on VR
  or on Skyrim versions other than 1.5.97, 1.6.1170 and 1.7.104). Beside it, the creature's own Brightness (a share of the main
  Brightness) and Always lit (lit even under Dark until noticed and while it sleeps).
- Finds the lighting by itself (Community Shaders with or without Light Placer, ENB, Vanilla) and makes each light for it.
- Where another creature lighting mod lights a creature, ours replaces its light there by default: a Light Placer light is hidden
  with Light Placer's own script bit and culled flag, a lit ability's light is culled, never removed or rewritten otherwise. A switch per mod gives
  its creatures back to its own light and turns ours off on them; a creature past the nearest we light keeps the other mod's light.
- It works from the game's events and a character's two 3D slots. A light's flicker, death fade and cast surge are keys the game's own
  dimmer controllers play. The one pass that runs each frame is the rows of light along a beam or breath, and only while one lives.

## Requires

SKSE, Address Library for SKSE Plugins and powerofthree's Tweaks; on Community Shaders also Light Placer 5.2.0 or newer; SKSE Menu
Framework for the menu. Skyrim VR: SKSE VR and the VR version of Address Library, with the VR build (a build on the wrong game
stays off and says so in a box). The lights' motion on VR needs VR Address Library 0.295.0
or newer (the first with the game's dimmer); with an older one the lights hold steady. The VR build is compiled, never played by the author.

## Settings

SKSE Menu Framework > Illuminated - Creature Lighting NG, saved to `Data\SKSE\Plugins\IlluminatedCreatureLightingNG\Settings.ini`.

## Building

`build.bat` (git, xmake 3 and the Visual Studio C++ tools): CommonLib at the pinned commit, the DLL, then the off-game tests
(`tests/testanima.cpp`, the game-free part in `src/AnimaMath.h`). For Skyrim VR: run `build.bat` once first with `GLOW_VR` not set
(`set GLOW_VR=` clears it; it fetches CommonLib into `lib\commonlibsse-ng` at the pinned commit), then `git -C lib\commonlibsse-ng
submodule update --init extern/openvr`, then `build.bat` with `GLOW_VR=1` set (a VR-only build).

## Credits

The way a light is made and registered follows ReLight's, used with Truman's permission. The `Character::Load3D` hook follows Light
Placer's (powerof3, GPL-3.0, with permission). The game's light dimmer was read off CommonLibSSE-NG #477 and Baked Goods by ItzIvy05
(MIT / GPL-3.0). Light spots and relative colors after iLluminous Elementals (RogueUnicorn00); Darenii's creatures after Darenii's
Spells - Creatures - CS Lights Addon (ShreditTES, with permission).

## Third-party files

`src/SKSEMenuFramework.h` is SKSE Menu Framework's own header by Thiago Kaique, copied unchanged from
[SKSE-Menu-Framework-3-Example](https://github.com/QTR-Modding/SKSE-Menu-Framework-3-Example), MIT licensed
(see `src/SKSEMenuFramework.LICENSE.txt`).

`src/DevBenchAPI.h` and `src/DevBenchAPI.cpp` are devbench's own interface files, MIT licensed by
their author (see `src/DevBenchAPI.LICENSE.txt`) and copied unchanged. devbench is not required.
