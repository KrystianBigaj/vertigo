# Vertigo

A flight simulator by Anton Norup Sørensen, written for DOS and Linux from 1994 to 2002. This
version runs on Windows, Linux and Android, and draws with OpenGL.

![An F-14 in a hard turn with afterburner, white streaks behind its wing tips](docs/images/turn.png)

The flight model is the original one. The forces on each part of the wings, on the body, the
tail and every wheel are calculated separately, many times per second. The engines of the jets
can stall and flame out, and landing on the carrier takes some practice.


## What you can fly

- Grumman F-14A Tomcat, British Aerospace Sea Harrier, Lockheed F-104 Starfighter
- Lockheed U-2, North American X-15A-2
- Vought F4U-1 Corsair, Saab MFI-17 Supporter
- Grumman Lunar Module

You start on the runway, on the deck or the catapult of an aircraft carrier that moves with the
sea, on the approach to one of them, at 50,000 feet, or on and above the Moon. By day, by night,
at dusk or at dawn.

| | |
|---|---|
| ![Cockpit of the F-14 on the approach to the carrier](docs/images/approach.png) | ![F-14 on the catapult at dusk, afterburners against the blast deflector](docs/images/catapult.png) |
| Approach to the carrier | On the catapult at dusk |
| ![The Lunar Module descending to the surface of the Moon](docs/images/moon.png) | ![The cockpit on a phone, with the controls on the screen](docs/images/phone.png) |
| Descent to the Moon | On a phone, with the controls on the screen |


## What is new

Everything here is compared to the original, version 0.26.

### Mods

**Mods** in the main menu shows what this version adds. Each part can be switched off on its
own, also during a flight. With all of them off, an aircraft flies exactly as it does without
these additions.

![The Mods window with its seven switches](docs/images/mods.png)

| Switch | What it does |
|---|---|
| Engine flames, moving nozzles | Afterburners, rocket engines, and at night the exhausts of the piston engines. The nozzles of the F-14 and the F-104 open and close, those of the Harrier turn. |
| Engine smoke, contrails | Smoke at high power, most of all from the F-104, and frozen water in the very cold air between 9.6 and 16 km. |
| White streaks behind the wing tips | They appear when the wings have to carry a lot in humid air, so in tight turns and not just at high speed. |
| Aircraft break into pieces | The faster the impact, the more pieces. They fly, bounce, slide and sink on their own. |
| Explosions and fire | As large as the fuel that is left. Targets that are shot down explode too. |
| Buildings, ship and targets are solid | You can crash into the hangars, the tower, the side of the carrier and the targets. |
| Wings break off with too many G's | With full tanks from 4.5 G in the U-2 to 13 G in the F-14, with a warning before. |

| | |
|---|---|
| ![Explosion of an F-14 on the runway](docs/images/explosion.png) | ![Burning pieces of the aircraft flying along the runway](docs/images/pieces.png) |
| ![An F-14 that has hit the stern of the carrier at dusk](docs/images/ramp-strike.png) | ![An F-14 that has lost a wing in a turn that was too tight](docs/images/wing.png) |

### A landscape of up to 500 km

The original drew the mountains up to 8 km away. Now it is 40 km, and
**Program Setup → Graphics → Landscape drawing distance** goes up to 500 km. The triangles get
larger with the distance, so that it takes a PC only about 3 ms to prepare a frame with 500 km.

| 8 km, as in the original | 40 km | 500 km |
|---|---|---|
| ![Gray haze with a small piece of land](docs/images/distance-8.png) | ![Land and sea that fade away in the haze](docs/images/distance-40.png) | ![Mountains and lakes up to the horizon](docs/images/distance-500.png) |

The landscape repeats itself every 64 km, so with long distances you see the same mountains again.

### Platforms

- Windows and Linux with OpenGL 3.3, Android with OpenGL ES 3.0, all as 64 bit programs
- Any window size, full screen, smooth edges
- On phones and tablets: stick, throttle and buttons on the screen, or tilting; game pads work too
- On Windows, no other libraries are needed

### Corrected errors

About thirty errors of the original, some examples:

- About one of a thousand starts froze, while the game was looking for a landscape
- The auto-throttle of the F-14 went to idle or full power when it was switched on
- The Harrier lost 15 percent of its thrust also when flying straight ahead
- The last 4.6 meters of the carrier deck had no floor
- Parked aircraft slid away on the deck, and the F-14 slowly rolled by itself
- Buildings and ships could be seen through the hills in front of them

[BUILD.TXT](BUILD.TXT) has all of them, and more about what was changed and why.


## Build and run

### Windows

Needs Visual Studio 2022 or 2026 with "Desktop development with C++". Open `Vertigo.sln`, select
*Release* and *x64*, and press F5. The program is `build\Release\Vertigo.exe`.

### Linux

```sh
sudo apt install gcc make pkgconf libsdl2-dev
make run
```

### Android

Needs the Android SDK, the NDK r28 or newer and a JDK, on Windows. The package is
`build\android\Vertigo.apk`, for Android 8.0 or newer. `-Install` also puts it on a phone that is
connected by USB.

```powershell
powershell -ExecutionPolicy Bypass -File android\build.ps1 -Install
```

[BUILD.TXT](BUILD.TXT) has the details for all three.

Tested on Windows 11, on Ubuntu in WSL, and on a virtual phone with Android 16.


## Controls

| | |
|---|---|
| Mouse or joystick | Stick. The left button fires, the right one is the wheel brake |
| `F1` – `F4` | Throttle: idle, less, more, full. `F4` again for the afterburner |
| `F5` – `F8` | Flaps |
| `Z` `X` `C` | Rudder: left, center, right |
| `G` `H` `B` `W` | Landing gear, arrestor hook, air brake, wheel brakes |
| `E` | Starts the jet engines, switches the rocket engines on and off |
| `Shift`+`R` | Fills the fuel tanks, also in the air |
| `Home` `Insert` `End` | Views from the tower or the carrier, around the aircraft, from behind |
| `P` `Esc` | Pause, main menu |
| `Alt`+`Enter` | Full screen |

All of them are in [keys.txt](VERTIGO/keys.txt), those of the touch screen in
[touch.txt](VERTIGO/touch.txt). The [manual](VERTIGO/vertigo.txt) describes the aircraft, the
instruments and how to land on the carrier. The game shows them in its Help menu.


## Where things are

The branch `master` has the original sources, `opengl` has this version.

| | |
|---|---|
| `VERTIGO/` | The game, with its data and the manual |
| `VERTIGO/platform/` | Window, input, sound, menus and OpenGL, in place of the Allegro and CGUI libraries |
| `VERTIGO/terrain.c` | The landscape |
| `VERTIGO/effects.c`, `blast.c`, `wreck.c` | Flames and trails, explosions, aircraft that break |
| `VERTIGO/mods.h` | The list of the switches |
| `android/` | Build script and activity for Android |


## License and credits

GNU General Public License, version 2: see [license.txt](VERTIGO/license.txt).

Vertigo is by Anton Norup Sørensen. The [manual](VERTIGO/vertigo.txt) names everyone who helped
him with models, sounds and data. This is an unofficial version, and he has no part in its
changes or their errors.
