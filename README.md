<img src="docs/mame4p-logo.png" alt="MAME4P logo" width="200">

# MAME4P

MAME4P is an unofficial fork of MAME 0.289 for Macs with Apple silicon and macOS 15 or later. Originally built to make Konami M2 emulation run at full speed on MacOS, hence the name MAME4P(olystars), it has since been expanded upon to be an ARM-based Mac-focused fork of the emulator that's been built to run hard-to-emulate and sometimes outright broken games well on Apple silicon.

Check out **[FORK.md](FORK.md) for full changes and credits**, how they were tested, who they come from, and how to build the program.

It isn't made or supported by the MAME team. Please don't report its faults to them. MAME is a registered trademark of Gregory Ember, and of course no games are included.

## MAME 0.289 and MAME4P side by side

Regular MAME 0.289 is on the left, MAME4P on the right. Both ran on the same M1 iMac.

### Hydro Thunder and Offroad Thunder

![Hydro Thunder](docs/showcase/hydro-thunder.jpg)
![Offroad Thunder](docs/showcase/offroad-thunder.jpg)

Regular MAME stops at a black screen before either game loads. In MAME4P, both can be played at full speed with sound.

### Knights of Valour 3 HD

![Knights of Valour 3 HD](docs/showcase/knights-of-valour-3-hd.jpg)

Regular MAME 0.289 only shows a black screen. In MAME4P, the game can be played at full speed on an M1, with sound, the intro film and save states. It's based on the new driver that official MAME got after 0.289.

### Battle Tryst

![Battle Tryst](docs/showcase/battle-tryst.jpg)

Regular MAME goes black after the start-up test, because the game waits for an opening movie that never plays. MAME4P plays the movies, and the fights have their shadows and proper textures.

### Racing Jam DX

![Racing Jam DX](docs/showcase/racing-jam-dx.jpg)

Regular MAME gets stuck in the graphics test. MAME4P starts the game, and all four race courses can be driven to the finish, with a working rear-view mirror and manual gears.

### Cruis'n Exotica

![Cruis'n Exotica](docs/showcase/cruisn-exotica.jpg)

In regular MAME, the other cars are black shapes and nothing has light or shade. In MAME4P, the cars have their colours, light and shadows, and all eleven courses run at full speed.

### Silent Scope 2

![Silent Scope 2](docs/showcase/silent-scope-2.jpg)

Regular MAME covers the sky and the river with noise and stripes, and puts black boxes behind the text. MAME4P shows the scene properly, and the scope moves twice as smoothly.

### Hang Pilot

![Hang Pilot](docs/showcase/hang-pilot.jpg)

The night sky on the Medium course is plain white in regular MAME. MAME4P draws the clouds and the moon.

### The Grid

![The Grid](docs/showcase/the-grid.jpg)

Regular MAME draws everything at the same flat brightness. MAME4P adds the light and shade of the real machine, on the characters and in the arenas.

### Thrill Drive

![Thrill Drive](docs/showcase/thrill-drive.jpg)

The rear-view mirror is empty in regular MAME. It works in MAME4P, and the Japan and Europe courses can be chosen as well.

### Improved systems

- **Konami M2:** Battle Tryst, Tobe! Polystars, Heat of Eleven '98, Total Vice, Evil Night
- **Konami Cobra:** Fighting Wu-Shu 2nd!, Racing Jam DX
- **Konami NWK-TR:** Thrill Drive, Racing Jam, Racing Jam: Chapter II
- **Konami GTI Club and related boards:** GTI Club, Solar Assault, Operation Thunder Hurricane, Hang Pilot, Winding Heat, Midnight Run, Jet Wave
- **Konami Hornet:** Gradius IV, Silent Scope, Silent Scope 2, NBA Play By Play, Teraburst
- **Konami GX:** Gokujou Parodius, Sexy Parodius, TwinBee Yahhoo!, Salamander 2, Lethal Enforcers II, Golfing Greats 2, Racin' Force
- **Midway Quicksilver II:** Hydro Thunder, Offroad Thunder
- **Midway Zeus:** Mortal Kombat 4, Invasion: The Abductors
- **Midway Zeus 2:** Cruis'n Exotica, The Grid
- **Taito Wolf:** Psychic Force 2012
- **Taito F3:** RayForce, Darius Gaiden, Command War
- **Taito's Zoom sound boards:** RayStorm, G-Darius Ver.2 and G-NET games
- **Sega System 32:** Title Fight, Rad Mobile
- **Sega Titan Video:** Columns '97, and save states in Radiant Silvergun, Cotton 2, Shienryu, Die Hard Arcade and others
- **Sega Model 2:** save states in Virtua Fighter 2, Daytona USA, The House of the Dead and others; sound in Dead or Alive
- **IGS PolyGame Master:** Knights of Valour, Knights of Valour Plus, Photo Y2K 2, Flash 3-in-1
- **IGS PGM3:** Knights of Valour 3 HD
- **SNK Hyper Neo Geo 64:** Fatal Fury Wild Ambition, Buriki One, Xtreme Rally

Some of these fixes build on work by the MAME team, TrickoUK and aderumier. [FORK.md](FORK.md) says who did what.

---

For those unaware of what MAME is:

# MAME

## What is MAME?

MAME is a multi-purpose emulation framework.

MAME's purpose is to preserve decades of software history. As electronic technology continues to rush forward, MAME prevents this important "vintage" software from being lost and forgotten. This is achieved by documenting the hardware and how it functions. The source code to MAME serves as this documentation. The fact that the software is usable serves primarily to validate the accuracy of the documentation (how else can you prove that you have recreated the hardware faithfully?). Over time, MAME (originally stood for Multiple Arcade Machine Emulator) absorbed the sister-project MESS (Multi Emulator Super System), so MAME now documents a wide variety of (mostly vintage) computers, video game consoles and calculators, in addition to the arcade video games that were its initial focus.

## Where can I find out more?

* [Official MAME Development Team Site](https://www.mamedev.org/) (includes binary downloads, wiki, forums, and more)
* [MAME Testers](https://mametesters.org/) (official bug tracker for MAME)

### Community

* [MAME Forums on bannister.org](https://forums.bannister.org/ubbthreads.php?ubb=cfrm&c=5)
* [r/MAME](https://www.reddit.com/r/MAME/) on Reddit
* [MAMEWorld Forums](https://www.mameworld.info/ubbthreads/)

## Development

![Alt](https://repobeats.axiom.co/api/embed/8461d8ae4630322dafc736fc25782de214b49630.svg "Repobeats analytics image")

### CI status and code scanning

[![CI (Linux)](https://github.com/mamedev/mame/workflows/CI%20(Linux)/badge.svg)](https://github.com/mamedev/mame/actions/workflows/ci-linux.yml) [![CI (Windows](https://github.com/mamedev/mame/workflows/CI%20(Windows)/badge.svg)](https://github.com/mamedev/mame/actions/workflows/ci-windows.yml) [![CI (macOS)](https://github.com/mamedev/mame/workflows/CI%20(macOS)/badge.svg)](https://github.com/mamedev/mame/actions/workflows/ci-macos.yml) [![Compile UI translations](https://github.com/mamedev/mame/workflows/Compile%20UI%20translations/badge.svg)](https://github.com/mamedev/mame/actions/workflows/language.yml) [![Build documentation](https://github.com/mamedev/mame/workflows/Build%20documentation/badge.svg)](https://github.com/mamedev/mame/actions/workflows/docs.yml)  [![Coverity Scan Status](https://scan.coverity.com/projects/5727/badge.svg?flat=1)](https://scan.coverity.com/projects/mame-emulator)

### How to compile?

If you're on a UNIX-like system (including Linux and macOS), it could be as easy as typing

```
make
```

for a full build,

```
make SUBTARGET=tiny
```

for a build including a small subset of supported systems.

See the [Compiling MAME](http://docs.mamedev.org/initialsetup/compilingmame.html) page on our documentation site for more information, including prerequisites for macOS and popular Linux distributions.

For recent versions of macOS you need to install [Xcode](https://developer.apple.com/xcode/) including command-line tools and [SDL 2.0](https://github.com/libsdl-org/SDL/releases/latest).

For Windows users, we provide a ready-made [build environment](http://www.mamedev.org/tools/) based on MinGW-w64.

Visual Studio builds are also possible, but you still need [build environment](http://www.mamedev.org/tools/) based on MinGW-w64.
In order to generate solution and project files just run:

```
make vs2022
```
or use this command to build it directly using msbuild

```
make vs2022 MSBUILD=1
```

### Coding standard

MAME source code should be viewed and edited with your editor set to use four spaces per tab. Tabs are used for initial indentation of lines, with one tab used per indentation level. Spaces are used for other alignment within a line.

Some parts of the code follow [Allman style](https://en.wikipedia.org/wiki/Indent_style#Allman_style); some parts of the code follow [K&R style](https://en.wikipedia.org/wiki/Indent_style#K.26R_style) -- mostly depending on who wrote the original version. **Above all else, be consistent with what you modify, and keep whitespace changes to a minimum when modifying existing source.** For new code, the majority tends to prefer Allman style, so if you don't care much, use that.

All contributors need to either add a standard header for license info (on new files) or inform us of their wishes regarding which of the following licenses they would like their code to be made available under: the [BSD-3-Clause](http://opensource.org/licenses/BSD-3-Clause) license, the [LGPL-2.1](http://opensource.org/licenses/LGPL-2.1), or the [GPL-2.0](http://opensource.org/licenses/GPL-2.0).

See more specific [C++ Coding Guidelines](https://docs.mamedev.org/contributing/cxx.html) on our documentation web site.

## License

The MAME project as a whole is made available under the terms of the
[GNU General Public License, version 2](http://opensource.org/licenses/GPL-2.0)
or later (GPL-2.0+), since it contains code made available under multiple
GPL-compatible licenses.  A great majority of the source files (over 90%
including core files) are made available under the terms of the
[3-clause BSD License](http://opensource.org/licenses/BSD-3-Clause), and we
would encourage new contributors to make their contributions available under the
terms of this license.

Please note that MAME is a registered trademark of Gregory Ember, and permission
is required to use the "MAME" name, logo, or wordmark.

<a href="http://opensource.org/licenses/GPL-2.0" target="_blank">
<img align="right" width="100" src="https://opensource.org/wp-content/uploads/2009/06/OSIApproved.svg">
</a>

    Copyright (c) 1997-2026  MAMEdev and contributors

    This program is free software; you can redistribute it and/or modify it
    under the terms of the GNU General Public License version 2, as provided in
    docs/legal/GPL-2.0.

    This program is distributed in the hope that it will be useful, but WITHOUT
    ANY WARRANTY; without even the implied warranty of MERCHANTABILITY or
    FITNESS FOR A PARTICULAR PURPOSE.  See the GNU General Public License for
    more details.

Please see [COPYING](COPYING) for more details.
