#include "wfc_internal.h"

// Each 16x16 tile is expanded by the player's square footprint. Include
// every sector that can intersect it, conservatively including near misses.
// The resulting four-way flood certifies a continuous path, not just a chain
// of long shared edges (which can still pinch at an acute corner).
static void tileCenter(const room_t *r, int j, int *x, int *y)
{
    int across = (j % GRID) * TILE - 640 + TILE / 2;
    int along = r->sign * (r->portal + TILE / 2 + (j / GRID) * TILE);
    *x = r->cx + (r->horizontal ? along : across);
    *y = r->cy + (r->horizontal ? across : along);
}

boolean WFC_Grid(room_t *r)
{
    for (int i = 0; i < lab->count; i++)
    {
        cell_t *c = &r->cells[i];
        sector_t *s = c->sector;
        for (int j = 0; j < TILES; j++)
        {
            int x, y;
            tileCenter(r, j, &x, &y);
            if (x + PAD < c->left || x - PAD > c->right || y + PAD < c->bottom || y - PAD > c->top)
                continue;
            boolean touches = true;
            for (int k = 0; k < s->linecount; k++)
            {
                line_t *l = s->lines[k];
                int dx = l->dx / FRACUNIT, dy = l->dy / FRACUNIT;
                int cross = dx * (y - l->v1->y / FRACUNIT) - dy * (x - l->v1->x / FRACUNIT);
                if (l->backsector == s)
                    cross = -cross;
                if (cross > PAD * (abs(dx) + abs(dy)))
                {
                    touches = false;
                    break;
                }
            }
            if (!touches)
                continue;
            tile_t *t = &r->tiles[j];
            if (t->count >= 16)
                return false;
            t->ids[t->count++] = i;
            if (!c->lane && (fabs(WFC_Across(r, x, y)) == TILE / 2 ||
                             (lab->paths && abs(y - r->cy) == TILE / 2)))
                return false;
        }
    }
    for (int j = 0; j < TILES; j++)
    {
        int x, y;
        tileCenter(r, j, &x, &y);
        sector_t *s = R_PointInSubsector(x * FRACUNIT, y * FRACUNIT)->sector;
        int id = lab->owner[s - sectors] - 1 - r->index * lab->count;
        if (id < 0 || id >= lab->count)
            return false;
        r->tiles[j].center = id;
    }
    return true;
}

static boolean clear(tile_t *tile, room_t *r)
{
    fixed_t high = INT32_MIN, low = INT32_MAX, lid = INT32_MAX;
    for (int k = 0; k < tile->count; k++)
    {
        architecture_t s = r->cells[tile->ids[k]].target;
        if (s.floor > high)
            high = s.floor;
        if (s.floor < low)
            low = s.floor;
        if (s.ceiling < lid)
            lid = s.ceiling;
    }
    return tile->count && high - low <= 24 * FRACUNIT && lid - high >= 56 * FRACUNIT;
}

const char *WFC_Validate(room_t *r)
{
    solver_t *v = &r->solver;

    boolean changed = false;
    double total = 0, solid = 0, features = 0;
    for (int i = 0; i < lab->count; i++)
    {
        cell_t *c = &r->cells[i];
        architecture_t s = c->target;
        if (!WFC_Same(s, c->original))
            changed = true;
        c->reachable = false;
        if (c->lane && (s.floor || s.ceiling != 128 * FRACUNIT))
            return "lane obstructed";
        if (s.floor == s.ceiling)
            solid += c->area;
        else if (s.ceiling - s.floor < 56 * FRACUNIT)
            return "low clearance";
        if (s.role != OPEN)
            features += c->area;
        total += c->area;
        for (int k = 0; k < c->degree; k++)
        {
            architecture_t d = r->cells[c->neighbor[k]].target;
            if (!(lab->support[1 << s.role] & (1 << d.role)))
                return "neighbor conflict";
            if (s.floor != s.ceiling && d.floor != d.ceiling &&
                (abs(s.floor - d.floor) > 24 * FRACUNIT || s.ceiling - d.floor < 56 * FRACUNIT))
                return "unsafe step";
        }
    }
    if (!changed)
        return "identical replacement";
    v->solid = 100 * solid / total;
    v->open = 100 - v->solid;
    v->features = 100 * features / total;
    if (v->solid > lab->solidMax || v->open < lab->openMin || v->features > lab->featureMax)
        return "area limits";
    boolean seen[TILES] = {0};
    int queue[TILES], head = 0, tail = 0;
    int start = lab->paths ? (GRID / 2) * GRID + GRID / 2 : GRID / 2;
    if (!clear(&r->tiles[start], r))
        return "portal blocked";
    seen[start] = true;
    queue[tail++] = start;
    while (head < tail)
    {
        int i = queue[head++];
        tile_t *t = &r->tiles[i];
        r->cells[t->center].reachable = true;
        int offsets[] = {-GRID, GRID, -1, 1};
        for (int k = 0; k < 4; k++)
        {
            int j = i + offsets[k];
            if (j < 0 || j >= TILES || j % GRID < 1 || j % GRID >= GRID - 1 ||
                j / GRID == GRID - 1 || seen[j])
                continue;
            if (j < GRID && (lab->paths || abs(j * TILE - 640 + TILE / 2) > 192))
                continue;
            if (!clear(&r->tiles[j], r))
                continue;
            seen[j] = true;
            queue[tail++] = j;
        }
    }
    v->connected = 100. * tail / TILES;
    if (lab->paths && (!seen[GRID + GRID / 2] || !seen[GRID * (GRID / 2) + 1] ||
                       !seen[GRID * (GRID / 2 + 1) - 2]))
        return "isolated path approach";
    if (!seen[TILES - 2 * GRID + GRID / 2] || v->connected < lab->connectedMin)
        return "insufficient connected floor";
    for (int i = 0; i < lab->count; i++)
    {
        cell_t *c = &r->cells[i];
        if (!c->reachable && c->target.floor != c->target.ceiling)
            return "isolated open cell";
    }
    return NULL;
}
