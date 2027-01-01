# 001 · Procedural Voronoi and mixed polygon world

The experiment asks how far static geometry and local material references can
take a single exploration map in this port. Each complete episode map in the
selected IWAD contributes one original chamber, including secret maps.
There are no monsters, pickups, damaging specials or moving doors.
The normal player loadout and HUD belong to the engine.

## Run on macOS

Install the Xcode command line tools and Homebrew. From the repository root,
with a trusted, licensed registered or Ultimate DOOM installation, run

```sh
brew install sdl2 cmake python@3.14
# Omit this export for DOOM.WAD in the repository root.
export DOOMLAB_IWAD="$HOME/Games/DOOM/DOOM.WAD"
./launch-lab.sh hybrid 1993
```

The script sets up the lab when needed, generates and probes the map, then
starts the existing Mac executable. Use the arrow keys, Shift to run, Tab
for the automap and Space to activate the switch in the small north alcove of
the northeastern chamber. The conventional exit advances into the IWAD's
normal E1M2. Quit from the menu to end the experiment there. The pointer stays
free. Avoid loading saves from another generation, even within the same mode.

For individual steps, run

```sh
./setup-lab.sh
source .venv/bin/activate
python -m doomlab analyze
python -m doomlab generate --mode voronoi --seed 1993 --output generated/wads/voronoi.wad --probe
python -m doomlab validate generated/wads/voronoi.wad --probe
python -m doomlab play generated/wads/voronoi.wad
python -m doomlab suite --probe
python -m doomlab suite --policy static --probe
open generated/reports/index.html
```

All commands take `--iwad PATH` after the subcommand. Use a different output stem
for comparisons across seeds. A matching stem updates the previous lab run and
its report. The index includes only runs matching the current source profile fingerprint.
The HTML opens directly from disk. Choose a chamber in the index
selector, switch modes to compare it, and open a full-size SVG for the
sector numbers. North is up. The local files are

- `generated/profiles/E*M*.json` for the source measurements.
- `generated/wads/*.wad` and matching JSON sidecars for play and validation.
- `generated/previews/<stem>/` for seven scalable map layers and a northeast
  engine capture per room when probed.
- `generated/reports/index.html` and per-run JSON for the comparison and timings.

Keep these outputs local. Screenshots contain rendered game art. The PWAD
writer emits only E1M1 and its ten classic map lumps. The generator reads
resource names and dimensions, and the probe uses the local palette.
No source room coordinates enter the generator.

## Baseline and tooling

Baseline `7541abc` builds Linux DOOM 1.10 with Apple Clang, SDL2 and native
arm64 objects. The initial smoke test passed with SDL 2.32.10. The existing
ignored DOOM.WAD and doomu.wad link are left in place. The local installation
contains E1M1 through E4M9. Discovery uses markers and complete ordered map
records. The engine checks file names in priority order. The launcher makes
a temporary IWAD symlink in an isolated DOOMWADDIR, then passes
`-file <pwad> -warp 1 1 -nomouse` and a newline to the modified-game prompt.
The last lump of a given name wins. The engine retains its shareware restriction.

Python 3.14 and pinned wheels live in .venv. Shapely provides ordered bounded
Voronoi diagrams, clipping, planar faces and clearance operations. Pillow
encodes captured frames. The small graph uses a spanning tree plus cycles.
ZDBSP 1.19 from [rheit/zdbsp](https://github.com/rheit/zdbsp) is pinned in
setup-lab.sh and built in .doomlab. No compatible builder was installed at
baseline. The C flags supply the missing stdlib declaration in getopt.c.
`-R -q` builds zero-filled REJECT and keeps records. No extended or GL nodes.
The node builder and engine are separate processes.

## Method and boundaries

1. Polygonize directed edges with the front sector on the right. Vote by
   exterior edges on ambiguous source faces, dissolve same-sector faces,
   and retain disconnected components. Heights, sector lighting, specials,
   line angles and lengths come from the records. Wall weights estimate
   exposed spans times length, including masked opening rectangles without
   pixel alpha or occlusion. Flat weights use reconstructed area. The local
   E1M3, E3M2, E3M8 and E4M3 each have one unassigned sector. These have
   zero area weight and remain in record-level summaries. Prefix categories,
   sky exposure, small closed components, steps, recesses, elongated
   components and oriented spans are proxies. A component can be part of a room.
2. Pick prominent 128-high walls, secondary accents, trims, flat pairs,
   light contrast, height, rise and dimensions from each profile. Normalize
   local base elevations to ±8 so routes remain reversible. The shared axial
   circulation and repeating rectangular envelopes are deliberate controls.
   Piers, grouped sunken bays, stairs, platforms, soffits and courts vary.
   Hazard flats are visual only. The static doorway is permanently open.
3. Use `--mode voronoi` for full-room clipped cells, `mixed` for a rectilinear
   court and angular bays with a Voronoi corner, `hybrid` for a Voronoi court
   with deliberate perimeter divisions, or `orthogonal` for a rectangular
   control. Vary `--distribution poisson|random`, `--density 21` (sites per
   1024² in full chambers, scaled counts in smaller patches), `--relax 1`,
   `--min-wall 8`, `--min-area 2048`, `--passage 128`, `--minimum 768` and
   `--maximum 1408`. Dimensions use map units. Extreme combinations can be
   infeasible. Reduce density or minimums if partition retries are exhausted.
4. Intern and round shared coordinates, check coverage and clearance,
   split axial junctions and emit one directed boundary per span. Closed
   columns use coincident floor and ceiling. Shared lines have flag 4 and
   upper and lower materials. The mutable policy preserves one sector per
   cell. Static merges connected equal states within each room. Cell IDs
   remain stable for the same plan across both policies. Sidecar state is
   `[floor_z, ceiling_z, floor_flat, ceiling_flat, light, special, tag]`.
   Boundary step flags are front-to-back and reverse. They describe height
   feasibility. The separate navigation pass checks physical clearance.
   A null line denotes an optimized-away internal boundary.
5. Coalesce integer-coincident BSP vertices and remove collapsed segs.
   A collapsed leaf forces a different split cost, then a hard failure if
   none works. Match final directed endpoints and sidedef sectors to derive
   indices again. Add any missed BLOCKMAP crossings using exact intersections
   with the 128-unit grid. Validate coverage per block without modifying the
   finished file. Validate materials, records, sector ownership, leaf ranges,
   child tree, collision grid, exit and walkability. Treat inputs as trusted
   lab files. This validation is scoped to the generated format.

## Verification and limits

`./check-lab.sh` uses synthetic fixtures and the built node builder.
`./check-lab.sh full` also runs the original Mac smoke test, probes seeds
42 and 2027 in all modes, then regenerates and probes both policies for 1993.
The probe is an optional separate main linked to the same unmodified engine
objects. It walks forward from spawn for 35 game ticks and requires at least
64 units of progress. For the full network it resets at the beginning of each route, uses P_TryMove in steps of
at most eight units, settles to the floor, walks both directions, invokes
P_UseLines at the exit and requires ga_completed. It renders eight headings at
room centers and selected points along passages. Frame CPU time excludes
display, event processing and simulation. These samples cannot prove every
view safe or reproduce human input, all physics along routes or save loading.

| Source | Constraint in this port | Lab treatment |
|---|---|---|
| p_local.h, info.c, p_map.c | 16 radius, 56 height, 24 upward step, square collision box | Erode open space by 23, require reversible steps and full route width, probe actual movement |
| r_plane.c, r_defs.h, doomdef.h | 128 visplanes, 256 drawsegs, 320 × 64 opening shorts | Group surfaces, bend passages, measure sampled peaks. Some checks happen late or drop work |
| r_bsp.c, r_things.h | 32 solid clip ranges, 128 visible sprites | Limit sightlines and spawn only the player. Clip range peaks are uninstrumented |
| doomdata.h, p_setup.c | Signed 16-bit coordinates and reference fields, high child bit marks a leaf | Keep each record count below 32768, reserve -1 for missing sides, reject nonclassic nodes |
| m_fixed.h, p_maputl.c | 16.16 arithmetic, signed BLOCKMAP offsets, 128-unit blocks | Center map inside ±16384, cap grid lump at 32767 words, validate offsets and terminated lists |
| p_setup.c, p_sight.c, i_system.c | Quadratic REJECT, 6 MiB default zone | Require ceil(sectors² / 8) zero bytes and test native loading |

For seed 1993 the installed IWAD produced 36 rooms with 49 connections.
The single-room trials verified distinct Voronoi and mixed partitions before
the four-room route trial and full runs. The report records current counts,
sampled peaks and material deltas. No renderer or simulation changes were needed.

## Experiment 002 recommendation

Start on the mutable map. Pin horizontal topology, reserve a protected
circulation graph, validate proposed heights against current occupants and
reversible paths, then test one reversible sector change under the probe.
Measure clip ranges and pre-write capacity checks in a separate diagnostic
build before raising any limits. Defer WFC until those invariants hold.
