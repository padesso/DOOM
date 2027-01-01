#include "wfc_internal.h"

// Each 32x32 tile is expanded by the player's square footprint. Include
// every sector that can intersect it, conservatively including near misses.
// The resulting four-way flood certifies a continuous path, not just a chain
// of long shared edges (which can still pinch at an acute corner).
boolean WFC_Grid(room_t *r)
{
    for (int i = 0; i < lab->count; i++)
    {
        cell_t *c = &r->cells[i];
        sector_t *s = c->sector;
        for (int j = 0; j < TILES; j++)
        {
            int x = (j % GRID) * 32 - 624, y = (r->index ? 1 : -1) * (336 + (j / GRID) * 32);
            if (x + 32 < c->left || x - 32 > c->right || y + 32 < c->bottom || y - 32 > c->top)
                continue;
            boolean touches = true;
            for (int k = 0; k < s->linecount; k++)
            {
                line_t *l = s->lines[k];
                int dx = l->dx / FRACUNIT, dy = l->dy / FRACUNIT;
                int cross = dx * (y - l->v1->y / FRACUNIT) - dy * (x - l->v1->x / FRACUNIT);
                if (l->backsector == s)
                    cross = -cross;
                if (cross > 32 * (abs(dx) + abs(dy)))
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
            if (abs(x) == 16 && !c->lane)
                return false;
        }
    }
    for (int j = 0; j < TILES; j++)
    {
        int x = (j % GRID) * 32 - 624, y = (r->index ? 1 : -1) * (336 + (j / GRID) * 32);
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
    if (lab->count > 128)
        return "renderer budget (use at most 128 cells per room)";
    double total = 0, solid = 0, features = 0;
    for (int i = 0; i < lab->count; i++)
    {
        cell_t *c = &r->cells[i];
        architecture_t s = c->target;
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
    v->solid = 100 * solid / total;
    v->open = 100 - v->solid;
    v->features = 100 * features / total;
    if (v->solid > lab->solidMax || v->open < lab->openMin || v->features > lab->featureMax)
        return "area limits";
    boolean seen[TILES] = {0};
    int queue[TILES], head = 0, tail = 0;
    int start = GRID / 2;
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
            if (j < 0 || j >= TILES || j % GRID == 0 || j % GRID == GRID - 1 ||
                j / GRID == GRID - 1 || seen[j])
                continue;
            if (!j || (j < GRID && abs(j * 32 - 624) > 176))
                continue;
            if (!clear(&r->tiles[j], r))
                continue;
            seen[j] = true;
            queue[tail++] = j;
        }
    }
    v->connected = 100. * tail / TILES;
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
