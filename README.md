# DOOM on macOS

This fork builds the original Linux DOOM 1.10 engine with Apple Clang and SDL2.
The [original release notes](README.TXT) and [license](LICENSE.TXT) are preserved.

## Build and check

Install the Xcode command line tools and Homebrew, then run these commands from the repository root.

```sh
brew install sdl2
make -C linuxdoom-1.10 -j4
make -C linuxdoom-1.10 check
```

The checks verify the missing-IWAD diagnostic, then use a temporary synthetic WAD
and SDL's dummy drivers to test rendering, keyboard and mouse input, sound effects,
configuration, save round trips and large saves.
No game data is required. Use `make -C linuxdoom-1.10 clean` to remove build products.

## Run with your game data

Use a trusted classic IWAD from your own installation. Set `DOOMWADDIR` to
the directory containing the file. For example, if you have a copy of
`doom.wad` in `~/Games/DOOM`, run this from the repository root.

```sh
DOOMWADDIR="$HOME/Games/DOOM" ./linuxdoom-1.10/macos/doom
```

Without `DOOMWADDIR` the engine searches the working directory.
If multiple games are present, it prefers `doom2.wad` over `doom.wad`.
On a case-sensitive volume use lowercase filenames. Use `doomu.wad` for
Ultimate DOOM with episode four.

Use the arrow keys to move and turn, Control to fire, Space to use, Shift
to run and Escape for the menu. Append `-nomouse` to leave the pointer free.
Settings go to `~/.doomrc` by default. Save games use the engine's native
struct layout, so keep them separate from saves made by other builds.

## Music on macOS

Press **backtick** (`` ` ``, below Esc) during gameplay to cycle through
the three modes. The HUD shows the new mode. A short crossfade keeps the
current song in time, including held notes. Gameplay bindings take priority.
If you already use that key, set `key_music` to an unused ASCII key code
in the config file (for example, `key_music 92` for backslash). Zero selects
the physical key below Esc.

| Mode | Sound |
| --- | --- |
| **SB16 Classic** (startup default) | Nine FM voices, OPL2-compatible mono |
| **SB16 Enhanced** | Eighteen OPL3 voices with left, center and right panning |
| **Mac MIDI** | Apple's built-in DLS General MIDI synthesizer |

The selection lasts until you quit. The engine reads [MUS scores](https://moddingwiki.shikadi.net/wiki/MUS_Format)
and the FM instrument bank (`GENMIDI`) directly from your WAD. The FM modes
use the alternate title score (`D_INTROA`) when present. Mac MIDI is the
fallback if the bank is missing, truncated or has a different header.
No separate music files are needed.

The Mac build includes [Nuked OPL3 1.8](https://github.com/nukeykt/Nuked-OPL3/tree/267ec689abd2792469698a85bec1ebb4d57254ce),
© 2013–2020 Nuke.YKT, under [LGPL 2.1 or later](linuxdoom-1.10/third_party/nuked-opl3/LICENSE).
The local change to its output stage softens high peaks before the mix is
converted to 16-bit samples. The FM driver uses [Chocolate DOOM's OPL implementation](https://github.com/chocolate-doom/chocolate-doom/blob/17ec6052eec645601baa2f921b56a96d4aa5aa73/src/i_oplmusic.c)
as a reference. Pitch, dynamics and voice allocation approximate the DOS driver.

Use **Options → Sound Volume** to adjust music independently of sound effects.
Launch with `-nomusic` to disable the synth. Missing or unsupported music (such as
MIDI replacements in custom WADs) is skipped. Treat WADs and saves as trusted input.

## DOOM Architecture Laboratory

[Experiment 001](experiments/001_procedural_architecture/README.md) builds an
original, connected E1M1 replacement from aggregate measurements of your own
registered or Ultimate DOOM IWAD. On macOS with SDL2, CMake, Git and Python 3.14,
set `DOOMLAB_IWAD` to its absolute path (defaults to `./DOOM.WAD`) and run
`./launch-lab.sh hybrid 1993`. Generated maps, captures and reports stay local.

[Experiment 002](experiments/002_reversible_reconstruction/README.md) connects
six Voronoi rooms with seven passages. Run `./launch-reconstruction.sh`,
walk straight out of A and pause in the passage. Its walls retract and its
ceiling rises as A rebuilds. Return early to reverse the wave. Press V to
track the latest departure. Use `--rooms 4` for the hub or `--rooms 2` for A–B.
Use `./check-reconstruction.sh full` for the native four-density stress test.
