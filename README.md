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

The engine reads the original [MUS scores](https://moddingwiki.shikadi.net/wiki/MUS_Format)
directly from your WAD. Apple's built-in DLS synthesizer supplies the General MIDI
instruments, so the timbre can differ from a DOS sound card. No extra sound bank
or extracted music files are required.

Use **Options → Sound Volume** to adjust music independently of sound effects.
Launch with `-nomusic` to disable the synth. Missing or unsupported music (such as
MIDI replacements in custom WADs) is skipped. Treat WADs and saves as trusted input.

## DOOM Architecture Laboratory

[Experiment 001](experiments/001_procedural_architecture/README.md) builds an
original, connected E1M1 replacement from aggregate measurements of your own
registered or Ultimate DOOM IWAD. On macOS with SDL2, CMake, Git and Python 3.14,
set `DOOMLAB_IWAD` to its absolute path (defaults to `./DOOM.WAD`) and run
`./launch-lab.sh hybrid 1993`. Generated maps, captures and reports stay local.

[Experiment 002](experiments/002_reversible_reconstruction/README.md) changes
two Voronoi rooms in place on a fixed BSP. Run `./launch-reconstruction.sh`,
walk straight into the corridor and turn around. Reenter to reverse the wave.
Use `./check-reconstruction.sh full` for the native four-density stress test.
