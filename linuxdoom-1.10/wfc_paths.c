// V004 has seven short links. Slices are ordered south to north or west to
// east. Each slice contains a retracting bay, a level aisle and a second bay.
#include "wfc_internal.h"

const int WFC_Links[LINKS][2] = {{0, 1}, {1, 2}, {2, 3}, {4, 3}, {5, 4}, {0, 5}, {1, 4}};

void WFC_PathLayout(void)
{
    for (int i = 0; i < lab->roomCount; i++)
    {
        room_t *r = lab->rooms + i;
        r->cx = i < 3 ? -832 : 832;
        r->cy = ((i < 3 ? i : 5 - i) - 1) * 1664;
        r->horizontal = false;
        r->sign = 1;
        r->portal = -640;
    }
}

boolean WFC_PathCell(int index, const cell_t *c)
{
    static const int limits[] = {-224, -96, 96, 224};
    int k = index / PATH_CELLS, slice = index % PATH_CELLS / 3, part = index % 3;
    room_t *a = &lab->rooms[WFC_Links[k][0]];
    room_t *b = &lab->rooms[WFC_Links[k][1]];
    boolean horizontal = a->cy == b->cy;
    int along = 640 + slice * 64;
    int x = a->cx + (horizontal ? along : limits[part]);
    int y = a->cy + (horizontal ? limits[part] : along);
    int width = limits[part + 1] - limits[part];
    boolean lane = part == 1;
    return c->left == x && c->bottom == y && c->right == x + (horizontal ? 64 : width) &&
           c->top == y + (horizontal ? width : 64) && c->area == 64 * width && c->lane == lane &&
           c->current.role == (lane ? OPEN : SOLID) &&
           c->current.floor == (lane ? 0 : 128 * FRACUNIT) && c->current.ceiling == 128 * FRACUNIT;
}

boolean WFC_PathEdge(int a, int b, const line_t *line)
{
    boolean portal = a < lab->mutableCount;
    int id = (portal ? b : a) - lab->mutableCount;
    int k = id / PATH_CELLS, slice = id % PATH_CELLS / 3, part = id % 3;
    const int *ends = WFC_Links[k];
    room_t *start = &lab->rooms[ends[0]];
    boolean horizontal = start->cy == lab->rooms[ends[1]].cy;
    vertex_t *v = line->v1;
    int along = horizontal ? v->x / FRACUNIT - start->cx : v->y / FRACUNIT - start->cy;
    int across = horizontal ? v->y / FRACUNIT - start->cy : v->x / FRACUNIT - start->cx;
    boolean crosswise = (horizontal ? line->dx : line->dy) == 0;
    if (line->dx && line->dy)
        return false;
    if (portal)
    {
        int room = a / lab->count;
        return crosswise && lab->cells[a].lane &&
               ((slice == 0 && room == ends[0] && along == 640) ||
                (slice == SLICES - 1 && room == ends[1] && along == 1024));
    }
    if (b == 65535)
        return !crosswise && ((part == 0 && across == -224) || (part == 2 && across == 224));
    // The compiler emits each shared edge from its earlier cell.
    return crosswise ? slice + 1 < SLICES && b == a + 3 : part < 2 && b == a + 1;
}

double WFC_PathDistance(const room_t *r, const cell_t *c)
{
    double nearest = INFINITY;
    for (int k = 0; k < LINKS; k++)
    {
        const int *ends = WFC_Links[k];
        if (r->index != ends[0] && r->index != ends[1])
            continue;
        const room_t *other = &lab->rooms[r->index == ends[0] ? ends[1] : ends[0]];
        boolean horizontal = r->cy == other->cy;
        int sign = r->index == ends[0] ? 1 : -1;
        double x = c->x - r->cx, y = c->y - r->cy;
        double depth = 640 - sign * (horizontal ? x : y);
        double side = fmax(0, fabs(horizontal ? y : x) - 224);
        nearest = fmin(nearest, hypot(depth, side));
    }
    return nearest;
}

static double ease(double x)
{
    x = fmax(0, fmin(1, x));
    return x * x * (3 - 2 * x);
}

// The leading edge travels along the path in the first fifth of the wave.
// Hold the bays open long enough to turn around, then rebuild in sequence.
static double opening(double progress, int slice)
{
    double t = progress - .20 * slice / (SLICES - 1);
    return ease(t / .18) * (1 - ease((t - .52) / .28));
}

static void section(cell_t *c, const room_t *owner, int slice, double openAmount)
{
    int profile = owner->valid && owner->progress >= .5 ? owner->nextProfile : owner->profile;
    theme_t *t = &lab->themes[profile];
    architecture_t s = c->original;
    s.flat = !c->lane && openAmount > 0 ? t->alt : t->flat;
    s.lid = t->lid;
    s.wall = c->lane ? t->wall : t->accent;
    s.light = t->light;
    if (lab->dark && openAmount > 0)
    {
        // A bright moving edge followed by alternating lit and shadowed bays.
        double lit = c->lane ? (slice % 2 ? 152 : 208) : (slice % 2 ? 232 : 176);
        s.light = lround(t->light + openAmount * (lit - t->light) + 64 * sin(M_PI * openAmount));
        if (s.light > 248)
            s.light = 248;
    }
    // No moving floor under the player. Recesses always exceed a 24-unit step.
    s.floor = c->lane ? 0 : lround((128 - (slice % 2 ? 64 : 96) * openAmount) * FRACUNIT);
    s.ceiling = lround((128 + (slice % 2 ? 48 : 96) * openAmount) * FRACUNIT);
    c->next = s;
}

void WFC_MovePaths(void)
{
    for (int k = 0; k < LINKS; k++)
    {
        const room_t *a = lab->rooms + WFC_Links[k][0];
        const room_t *b = lab->rooms + WFC_Links[k][1];
        cell_t *cells = lab->cells + lab->mutableCount + k * PATH_CELLS;
        for (int j = 0; j < SLICES; j++)
        {
            // A return trip may send two waves through the same slice.
            // The more open position wins, independent of room tick order.
            double amount = fmax(opening(a->progress, j), opening(b->progress, SLICES - 1 - j));
            const room_t *owner = j < SLICES / 2 ? a : b;
            for (int i = 0; i < 3; i++)
                section(cells + j * 3 + i, owner, j, amount);
        }
    }
    // A clipping failure rolls the whole path batch back. Retry from both
    // clocks on the next tick, including after the room itself commits.
    boolean blocked = !WFC_ApplyCells(lab->cells + lab->mutableCount, LINKS * PATH_CELLS);
    if (lab->trace && blocked != lab->pathBlocked)
        fprintf(stderr, "WFC paths %s tick %d\n", blocked ? "blocked" : "clear", leveltime);
    lab->pathBlocked = blocked;
}
