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
    MAX_ROOMS = 6,
    LINKS = 7,
    SLICES = 6,
    PATH_CELLS = SLICES * 3,
    // The dense four-room hub remains the largest supported map.
    MAX_CELLS = 4 * (CAP + 1) + 1,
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
    // World axis and direction from the junction into this room.
    boolean horizontal;
    int sign, portal, cx, cy;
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
    int count, roomCount, mutableCount;
    boolean paths, pathBlocked;
    theme_t themes[PROFILES];
    room_t rooms[MAX_ROOMS];
    cell_t cells[MAX_CELLS];
    int owner[MAX_CELLS];
    double width, jitter;
    int solidMax, openMin, connectedMin, featureMax, variation, contrast, retries, budget;
    boolean trace, retain, discard;
    int up, down, end, speed, selected, view;
    boolean diagnostics;
    unsigned support[1 << ROLES];
    boolean euclidean, dark;
} lab_t;
extern lab_t *lab;
extern const int WFC_Links[LINKS][2];
void WFC_PathLayout(void);
boolean WFC_PathCell(int index, const cell_t *c);
boolean WFC_PathEdge(int a, int b, const line_t *line);
double WFC_PathDistance(const room_t *r, const cell_t *c);
void WFC_MovePaths(void);

// Circuit rooms use north-up grids. Older rooms face away from the hub.
// Coordinates here are in map units. Legacy layouts use a zero origin.
static inline double WFC_Across(const room_t *r, double x, double y)
{
    return r->horizontal ? y : x - r->cx;
}
static inline double WFC_Outward(const room_t *r, double x, double y)
{
    return r->sign * (r->horizontal ? x : y - r->cy);
}
static inline fixed_t WFC_Depth(const room_t *r, const mobj_t *mo)
{
    if (lab->paths)
    {
        int dx = abs(mo->x - r->cx * FRACUNIT);
        int dy = abs(mo->y - r->cy * FRACUNIT);
        return 640 * FRACUNIT - (dx > dy ? dx : dy);
    }
    return r->sign * (r->horizontal ? mo->x : mo->y) - r->portal * FRACUNIT;
}

static inline boolean WFC_Same(architecture_t a, architecture_t b)
{
    return a.floor == b.floor && a.ceiling == b.ceiling && a.flat == b.flat && a.lid == b.lid &&
           a.wall == b.wall && a.light == b.light;
}
boolean WFC_ApplyCells(cell_t *cells, int count);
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
