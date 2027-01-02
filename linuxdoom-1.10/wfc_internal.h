#ifndef WFC_INTERNAL_H
#define WFC_INTERNAL_H
#include "doomdef.h"
#include "doomstat.h"
#include "p_local.h"
#include "r_state.h"
#include "wfc.h"
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

enum
{
    CAP = 256,
    TILE = 16,
    PAD = TILE / 2 + 16,
    GRID = 1280 / TILE,
    TILES = GRID * GRID,
    DEGREE = 24,
    PROFILES = 6
};
typedef enum
{
    OPEN,
    SOLID,
    PILLAR,
    PLATFORM,
    ELEVATED,
    RECESSED,
    LIQUID,
    LOW,
    TALL,
    CATHEDRAL,
    ROLES
} role_t;
typedef struct
{
    fixed_t floor, ceiling;
    short flat, lid, light, wall;
    role_t role;
} architecture_t;
typedef struct
{
    char name[5];
    int light, rise, mass, flat, lid, alt, liquid, wall, accent;
} theme_t;
typedef struct
{
    sector_t *sector;
    architecture_t original, target, current, next;
    double x, y, area, perimeter, distance[2], progress;
    int left, right, bottom, top;
    int degree, neighbor[DEGREE];
    boolean lane, portal, reachable;
    unsigned mask;
    double entropy;
} cell_t;
typedef enum
{
    STABLE,
    RELEASED,
    SOLVING,
    VALIDATING,
    RECONSTRUCTING,
    RESTORING,
    COMMITTED
} phase_t;
typedef struct
{
    short count, ids[16], center;
} tile_t;
typedef struct
{
    unsigned rng;
    int attempts, decisions, contradictions;
    double ms, solid, open, connected, features;
    const char *failure;
} solver_t;
typedef struct
{
    tile_t tiles[TILES];
    solver_t solver;
    cell_t *cells;
    int index, profile, nextProfile, selection;
    unsigned seed, targetSeed;
    phase_t phase;
    boolean occupied, valid, paused, blocked;
    int active, position, step;
    unsigned nonce;
    boolean replay;
    double progress;
} room_t;
typedef struct
{
    int count;
    theme_t themes[PROFILES];
    room_t rooms[2];
    cell_t cells[2 * CAP + 3];
    int owner[2 * CAP + 3];
    double width, jitter;
    int solidMax, openMin, connectedMin, featureMax, variation, contrast, retries, budget;
    boolean trace, retain, discard;
    int up, down, end, speed, selected, view;
    boolean diagnostics;
    unsigned support[1 << ROLES];
    boolean euclidean, dark;
} lab_t;
extern lab_t *lab;
static inline boolean WFC_Same(architecture_t a, architecture_t b)
{
    return a.floor == b.floor && a.ceiling == b.ceiling && a.flat == b.flat && a.lid == b.lid &&
           a.wall == b.wall && a.light == b.light;
}
boolean WFC_Apply(room_t *r);
boolean WFC_Animate(room_t *r, double progress);
void WFC_Configure(void);
void WFC_Rules(void);
architecture_t WFC_State(theme_t *t, role_t role);
boolean WFC_Grid(room_t *r);
const char *WFC_Validate(room_t *r);
void WFC_Begin(room_t *r);
void WFC_Solve(room_t *r);
#endif
