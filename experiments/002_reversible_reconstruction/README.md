# 002 · Reversible spatial reconstruction

## Play on macOS

Install the Xcode command line tools, SDL2, CMake, Git and Python 3.14 as for
[Experiment 001](../001_procedural_architecture/README.md). Put your licensed
registered or Ultimate DOOM.WAD at the repository root or export its absolute
path in `DOOMLAB_IWAD`. From the root run

```sh
./launch-reconstruction.sh
```

The launcher builds the port, derives six palettes from the IWAD and compiles
a local E1M1 replacement. Allow extra time on first use for the pinned node
builder and Python environment. The pointer is free and music is off.
No custom sounds, pickups, enemies, doors or damaging specials are added.
The standard HUD and weapon remain. Use a fresh level. Menu saves and loads are
disabled under `-reconstruct` because vanilla saves omit both endpoints.
Keep recorded demos out of this mode. A recorded save command can still
write its original slot.

### Finding your way

You start in A facing north toward B. Turn right in A to reach F.
All seven paths work in both directions. Tab opens the automap.

```text
C --- D
|     |
B --- E
|     |
A --- F
```

Leaving a room starts its own rebuild and opens every passage attached to
it. The walls retract and ceilings rise in six sections. The center aisle
stays level. Reentering a room during the wave reverses its clock. After
completion the replacement stays until you leave again.

### Manual acceptance

1. Walk forward with Up until you enter the narrow passage out of A. Stop
   and watch the walls open ahead. Turn around with Left or Right to see
   the wave spread into A. V shows the path, selected room and progress.
2. Return to A before the eight-second rebuild finishes. Watch the wave
   reverse. Leave again and check that the same seed resumes. Wait for
   completion and reenter to inspect the replacement.
3. Run from A into B and immediately back up into A. B starts rebuilding
   while A restores. The shared passage stays open while either wave needs
   it. U cycles through rooms until the next departure selects its source.
4. Take B–E and try both loops. Check that the east–west links move the
   same way as the north–south links. N shows the wave and connectivity.
   V hides diagnostics. Quit with the normal menu.

### Lab controls

Function keys, screen size, menus and the Tab automap retain their bindings.
The following controls apply in the experimental first-person view.
Configured gameplay keys take precedence. Demo recording and playback
ignore lab shortcuts.

| Keys | Action |
|---|---|
| U / I | Select room / cycle the next profile, including auto |
| G / O | Generate from stable state / generate with a new seed offset |
| H / J / K | Start or resume forward / reverse / pause or resume |
| [ / ] | Step back / forward at the current speed |
| Z / X | Halve / double speed between 0.25× and 4× |
| P / Y | Restore the current original / restore and replay the pending target |
| B / L | Switch graph vs direct distance at rest / toggle the lighting envelope |
| V / N | Toggle diagnostics / advance overhead view |

Developer commands can initiate motion from inside a chamber. Player safety
still applies. P and Y cannot recover a discarded or committed generation. The
ten N views show original polygons shaded by role, IDs, adjacency, distance,
entropy, current and target roles, wave, clearance lane and validated target
traversal. The circuit diagrams face north with green doorway markers. Older
layouts show the entrance at the bottom. The wave runs blue to amber to green.
Red means blocked and gray indicates missing data. In the role views, red
represents walls, greens represent floors, blue represents liquid and warm
colors represent tall ceilings. The HUD shows the selected room, occupancy,
phase, profile pair, seeds, active cells, WFC decisions, conflicts, attempt,
CPU time, FPS, visplanes, drawsegs, opening shorts and reachable area. The
solver restarts deterministically and has zero backtracking steps.

### Configuration

```sh
./launch-reconstruction.sh -- -diagnostics -band .8 -buildtime 12
./launch-reconstruction.sh --rooms 4
./launch-reconstruction.sh --rooms 2
./launch-reconstruction.sh --density 128 --seed 42 -- -band .25 -buildtime 12 -restoretime 6 -diagnostics
.venv/bin/python -m doomlab.reconstruct --suite --probe
```

The default six-room map uses `paths-<density>.wad` with 32–128 cells per room.
The four-room hub and original pair use `hub-<density>.wad` and
`rooms-<density>.wad` respectively, with 32–256 cells per room. The defaults
are 64 cells and seed 1993. Failed classic compilations or validation can
advance the geometry seed by up to 47 for six or four rooms or nine for two
rooms. The launcher prints and records the actual seed. Engine arguments follow
the double dash.

| Option | Default and meaning |
|---|---|
| `-wfcseed` | 0, unsigned offset in the room seed sequence |
| `-theme` / `-retain` | Auto prefers themes absent from the map and pending targets. Pin 0–5 or retain the current theme |
| `-discard` | Forget the pending target on full restoration. Default keeps it |
| `-buildtime` / `-restoretime` | 8 seconds each, rounded to ticks, range 0.5–120 |
| `-band` / `-jitter` | 0.20 width, 0 deterministic distance perturbation. Ranges 0.02–2 and 0–0.5 |
| `-euclidean` | Direct distance to the portal segment instead of the default centroid graph |
| `-decisions` / `-attempts` | 12 collapses per tick, 12 attempts per release. Maximum 64 and 32 |
| `-solidmax` / `-openmin` | 32% maximum closed and 60% minimum walkable area |
| `-connected` / `-features` | 45% minimum certified floor and 85% maximum non-OPEN role area |
| `-variation` / `-contrast` | 128 units maximum open plane deviation and 16 light units per accent |
| `-wfclog` | Log room crossings, per-decision seed, attempt, entropy, cell and role, plus rejection reasons |

## Implementation

**Substrate.** The 001 seed-1993 Voronoi atlas has 1,123 independent sectors
under mutable policy and 561 after static merging. Only the former preserves
every boundary. The new runtime-mutable mode reuses integer quantization,
orientation, shared edge splitting, offline ZDBSP, BLOCKMAP coverage, BSP
checks and final sidedef-to-sector reconciliation. It omits the exit panel.
Shared lines have flag 4, empty middles and full upper and lower walls.
Exteriors have flag 1. Each sector owns a uniform wall assignment. Sky ceilings
are excluded because adjacent sky sectors suppress the upper wall of a closed
cell. The generator checks coverage and clearance along each declared route.

**DLAB002.** The versioned lump follows the ten classic map lumps. All integers
are little endian. It contains no art. The JSON beside the PWAD expands the
graph for inspection and is unnecessary at runtime.

| Record | Layout and interpretation |
|---|---|
| Header | V004 for six, V003 for four or V002 for two, uint32 seed, four uint16 counts for density N, sectors, edges, themes |
| Six themes | Four ASCII map characters, bytes for light, rise, mass weight, reserved, then six 8-byte names for floor, lid, alternate, liquid, wall and accent |
| Cells | uint16 final sector, byte role, byte lane flag. N cells per room in alphabetical order, then 126 path cells in V004 or one approach per room and a junction in older layouts |
| Edges | Four uint16 fields for final linedef, front and back cell IDs and portal bit. 65535 back means exterior. Record order gives stable edge IDs |
| Trailer | FNV-1a 32 over the ten map payloads in order and all preceding extension bytes |

Version 004 places six 1,280-square rooms on a 1,664-unit grid. Links are
stored in AB, BC, CD, ED, FE, AF, BE order. Each runs north or east for 384
units. Each 64-unit slice contains a 128-wide bay, a level 192-wide aisle
and another 128-wide bay, ordered by increasing X or Y across the link.
The nearest room supplies each half’s materials. Both room clocks drive
each slice. The larger opening wins, so ending one wave cannot close a
passage still opening from the other side. The side floors stay at least
48 units above the aisle. Even a player running off a 16-unit platform
cannot reach a bay with the engine's 24-unit step.

Version 003 fixes four 1,280-square rooms on the south, north, east and
west axes at a distance of 1,344 from the origin. Each 448-wide opening
is 704 units from the origin. Four approaches lead to a 448-square junction.
The last five sectors are permanent. The engine projects the player and
clearance grid onto each room's axis so the same crossing, wave and safety
rules apply in every direction.

Version 002 retains the two centers at Y ±960, 448-wide openings at Y ±320
and approach ends at ±192. Its last three sectors are permanent.
Lane cells keep open geometry but change appearance.
The loaded map supplies initial states, wall IDs, directed endpoints and
therefore edge metrics, centroids, area, perimeter and variable adjacency.
The parser checks exact spans, map identity, resource references, ownership,
flags, initial planes, roles, portals and graph connectivity before ticking.
A mismatch disables the controller with a diagnostic. The checksum detects
mismatches. The classic map and IWAD must still be trusted.

**Solver.** The ticker handles stable, released, solving, validating, building,
restoring and committed states. Eight units of hysteresis on each side of the
boundary plus sector membership distinguish crossing from jitter. An early
return cancels an unfinished solve. WFC uses its own 32-bit LCG, weighted
Shannon entropy, minimum entropy selection and a bounded dirty stack
propagating bitset domains across each shared line. Repeated roles gain weight.
Profile orthogonality influences mass and measured rises influence platforms.
The compatibility table separates pillars from walls and requires transitions
around high floors and cathedral ceilings. Roles and weights live in
`wfc_rules.c` and `wfc_solver.c`. If the first four attempts fail on maps with
four or six rooms, subsequent attempts exclude closed walls and pillars to
avoid trapping small open cells. All attempts still require the same clearance
and area checks. Exhausting the attempt budget retains the previous room.

**Clearance.** Area checks use actual polygon areas. A four-way flood starts at
the room center (the entrance in older layouts) on a 16-unit lattice with every
tile expanded by the player's 16-unit square radius. It tests the combined
floor and ceiling envelope, 56-unit headroom and reversible 24-unit steps.
Every open cell must contain a reachable sample and the aisle ends must be
reachable. This conservative check can reject playable layouts. The lattice
only certifies navigation. WFC operates on the irregular graph.

**Motion.** Multi-source Dijkstra uses centroid distances through all cells.
The circuit wave starts at the doorways. For normalized distance d from the
nearest doorway, width w and room fraction P, local progress is
`clamp((P*(1+w)-d)/w,0,1)`. Older layouts use 1−d to start at the far wall. The
integer room clock uses a common denominator for both durations. Each tick
resamples immutable endpoints. Discharge lasts to 15%, eased retraction to 45%,
neutral hold to 55% with a material swap at 50%, extension to 90%, and
energization to 100%. Light follows the same band with a small deterministic
flicker. Closed planes meet at 16. Room floors stay between −8 and 16 to avoid
one-way drops during motion.

Before writing any geometry the controller checks the swept player footprint
and a conservative return route across to the aisle. It pauses the whole room
on conflict. Both planes of all changing cells are staged before non-crushing
P_ChangeSector checks, with rollback on failure. This avoids the partial states
of a sequence of single-plane T_MovePlane calls. Only changed sectors and wall
assignments are written. At commit the target becomes the stable original.

## Verification

Run `./check-reconstruction.sh` for 10 cycles at default density or
`./check-reconstruction.sh full` for 1,000 per density. Use
`./check-lab.sh full` for the Mac smoke tests and 001 regressions. Run
`./check-reconstruction.sh asan` for an AddressSanitizer build of the room
probe, 1,000 default-density cycles and eight additional layouts using
Euclidean distance, jitter and theme retention. Outputs under
`generated/reconstruction/` include PWADs, expanded JSON, wave captures 0–4
(original, active, restored, committed, diagnostic), two pairs showing motion
and rest at opposite ends of A–B (5–8) and test reports. Keep them local.
Captures contain rendered IWAD art.

The SDL dummy-driver probe links the native game objects, exercises
deterministic plane and wall fixtures, checks each of 281 wave samples in
reverse, perturbs domains, exhausts validation retries, injects malformed
records, uses P_TryMove and P_Ticker for crossings, and renders eight headings
at sampled times. The circuit test walks all 14 directed crossings and checks
randomized reversals, overlapping clocks, running approaches to open bays
and first-person image changes. The 281-sample reversal check includes
passage geometry and verifies that the circuit wave starts at doorways.
Full and ASan runs cover 32, 64 and 128 cells per room. Legacy tests walk all
12 directed hub trips and both trips in the original layout. They check early
returns, selection, concurrent changes and committed geometry. The hub stress
run rotates through all four rooms with one to four randomized reversals per
cycle. Checksums cover vertices, line and side references, nodes, segs,
subsectors and BLOCKMAP, excluding automap flags and renderer bookkeeping. The
independent IWAD-only run walks from spawn and renders eight headings. These
samples do not exhaust all cameras, seeds, save formats or human input.

### Mac qualification results

Four-room hub on Apple Silicon, 4,000 commits with unchanged topology.
The requested seed was 1993. The 256-cell map used fallback seed 2003.
Each row covers 1,000 cycles and 8,096 sampled render calls including fixtures.
Values are CPU averages. Tick cost includes probe assertions, traversal and
checksums but excludes timed rendering. Peak RSS grew by at most 32 KiB from
cycle 100 to 1,000, below the 2 MiB regression threshold. The controller uses
1,688,360 bytes allocated once per load.

| Cells per room | Tick µs | Solve ms | Retries | Render ms | Peak planes | Peak drawsegs | Opening shorts |
|---:|---:|---:|---:|---:|---:|---:|---:|
| 32 | 1.35 | 0.124 | 42 | 0.120 | 49 | 81 | 1,188 |
| 64 | 2.39 | 0.220 | 128 | 0.136 | 102 | 149 | 1,570 |
| 128 | 4.63 | 0.553 | 229 | 0.168 | 183 | 277 | 2,068 |
| 256 | 11.85 | 3.321 | 1,249 | 0.223 | 338 | 510 | 2,682 |

The original two-room qualification exposed three pre-existing reads outside arrays. The
sprite name list now has room for its null terminator. Grazing views of
short oblique segments use the tangent table modulo its half-turn period
and unsigned binary angles for sine indexing. These fixes also apply when
the lab is disabled. The extra layouts request seeds 42 and 2027. At 256
cells the hub compiled with fallback seeds 43 and 2030.

### Fixed capacities and limits

A 128-cell trial overflowed the original 128 planes, even with synchronized
distance groups and coarser lighting. Drawsegs also exceeded 256. The lab
uses 768 planes and 768 drawsegs, retaining continuous timing. Storage is
statically reserved in the executable. Without active metadata the original
128 and 256 limits still apply. The rendering algorithm, 32 clip ranges and
20,480 opening shorts are unchanged. Plane splits, clip insertions and opening
writes have pre-write guards. Resource safety relies on the bounded generated
substrate and empirical sampling. An extreme camera or custom layout can
still hit a guard or the engine's drawseg cutoff. Use 64 for exploration.

For Experiment 003, measure edge clearance and use the stable boundary IDs
for compatible wall sockets. Compare hierarchical grouping of cells into
bays against these navigation, retry and renderer measurements before
changing the solver.
