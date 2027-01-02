#include "wfc_internal.h"

// A sector has a uniform upper/lower material, checked at load time.
// Outside wall middles follow that material. Shared middles stay empty.
static void writeState(cell_t *c, architecture_t state)
{
    sector_t *s = c->sector;
    s->floorheight = state.floor;
    s->ceilingheight = state.ceiling;
    s->floorpic = state.flat;
    s->ceilingpic = state.lid;
    s->lightlevel = state.light;
    if (state.wall != c->current.wall)
    {
        for (int k = 0; k < s->linecount; k++)
        {
            line_t *l = s->lines[k];
            side_t *side = &sides[l->sidenum[l->backsector == s]];
            side->toptexture = side->bottomtexture = state.wall;
            if (!l->backsector)
                side->midtexture = state.wall;
        }
    }
}

static boolean moves(cell_t *c)
{
    return c->current.floor != c->next.floor || c->current.ceiling != c->next.ceiling;
}

boolean WFC_Apply(room_t *r)
{
    mobj_t *mo = players[consoleplayer].mo;
    // Do not let a closing wall seal the player in a bay. Require a
    // conservative clear route across to the fixed central aisle. All
    // intermediate floors are in [-8,16], including the retracting walls.
    fixed_t depth = WFC_Depth(r, mo);
    if (depth >= 0 && depth < 1280 * FRACUNIT)
    {
        if (lab->paths)
            depth = mo->y - (r->cy - 640) * FRACUNIT;
        fixed_t across = r->horizontal ? mo->y : mo->x - r->cx * FRACUNIT;
        // North and east portals can be crossed exactly on the outer edge.
        // Use the adjacent interior tile for that boundary sample.
        int row = depth / (TILE * FRACUNIT);
        int col = (across + 640 * FRACUNIT) / (TILE * FRACUNIT);
        if (depth == 1280 * FRACUNIT)
            row = GRID - 1;
        if (across == 640 * FRACUNIT)
            col = GRID - 1;
        if (row < 0 || row >= GRID || col < 0 || col >= GRID)
            return false;
        for (;;)
        {
            tile_t *tile = &r->tiles[row * GRID + col];
            for (int k = 0; k < tile->count; k++)
            {
                architecture_t a = r->cells[tile->ids[k]].next;
                if (a.ceiling < 72 * FRACUNIT || a.floor > 16 * FRACUNIT)
                    return false;
            }
            if (col == GRID / 2)
                break;
            col += col < GRID / 2 ? 1 : -1;
        }
    }
    // Conservative swept footprint. Keep every overlapping and neighboring
    // sector stationary, including at shared vertices and on rollback.
    for (int i = 0; i < lab->count; i++)
    {
        cell_t *c = &r->cells[i];
        if (!moves(c))
            continue;
        sector_t *s = c->sector;
        fixed_t pad = mo->radius + MAXMOVE;
        if (mo->x + pad < c->left * FRACUNIT || mo->x - pad > c->right * FRACUNIT ||
            mo->y + pad < c->bottom * FRACUNIT || mo->y - pad > c->top * FRACUNIT)
            continue;
        boolean near = true;
        for (int k = 0; k < s->linecount; k++)
        {
            line_t *l = s->lines[k];
            double x = (double)mo->x - l->v1->x, y = (double)mo->y - l->v1->y;
            double cross = l->dx * y - l->dy * x;
            if (l->backsector == s)
                cross = -cross;
            if (cross > (double)pad * (fabs((double)l->dx) + fabs((double)l->dy)))
            {
                near = false;
                break;
            }
        }
        if (near || s == mo->subsector->sector)
            return false;
    }
    return WFC_ApplyCells(r->cells, lab->count);
}

boolean WFC_ApplyCells(cell_t *cells, int count)
{
    // T_MovePlane checks one plane at a time. Stage the complete tick before
    // P_ChangeSector so clipping always sees both planes of every neighbor.
    for (int i = 0; i < count; i++)
    {
        cell_t *c = &cells[i];
        if (moves(c))
        {
            c->sector->floorheight = c->next.floor;
            c->sector->ceilingheight = c->next.ceiling;
        }
    }
    for (int i = 0; i < count; i++)
    {
        cell_t *c = &cells[i];
        if (moves(c) && P_ChangeSector(c->sector, false))
        {
            for (int j = 0; j < count; j++)
                if (moves(&cells[j]))
                    writeState(&cells[j], cells[j].current);
            for (int j = 0; j < count; j++)
                if (moves(&cells[j]))
                    P_ChangeSector(cells[j].sector, false);
            return false;
        }
    }
    for (int i = 0; i < count; i++)
    {
        cell_t *c = &cells[i];
        if (!WFC_Same(c->current, c->next))
            writeState(c, c->next);
        c->current = c->next;
    }
    return true;
}

static double smooth(double t)
{
    t = fmin(1, fmax(0, t));
    return t * t * (3 - 2 * t);
}

static double local(cell_t *c, double p, int id)
{
    double d = c->distance[lab->euclidean];
    // On the circuit, take the doorways apart first, in sight of the player.
    if (lab->paths)
        d = 1 - d;
    d += lab->jitter * ((id * 97 % 101) / 50. - 1) * d * (1 - d);
    if (p <= 0 || p >= 1)
        return p;
    return fmin(1, fmax(0, (p * (1 + lab->width) - (1 - d)) / lab->width));
}

static architecture_t interpolate(cell_t *c, int id, double t)
{
    if (t <= 0)
        return c->original;
    if (t >= 1)
        return c->target;
    architecture_t s = t < .5 ? c->original : c->target;
    double amount = t < .5 ? 1 - smooth((t - .15) / .30) : smooth((t - .55) / .35);
    s.floor = lround(s.floor * amount);
    s.ceiling = 128 * FRACUNIT + lround((s.ceiling - 128 * FRACUNIT) * amount);
    if (lab->dark)
    {
        double power = t < .5 ? 1 - smooth(t / .45) : smooth((t - .55) / .45);
        double flicker = t < .15 ? 6 * sin(id + 90 * t) * sin(t * M_PI / .15) : 0;
        s.light = 8 * lround((72 + (s.light - 72) * power + flicker) / 8);
    }
    return s;
}

boolean WFC_Animate(room_t *r, double progress)
{
    for (int i = 0; i < lab->count; i++)
    {
        cell_t *c = &r->cells[i];
        c->next = interpolate(c, i, local(c, progress, i));
    }
    r->blocked = !WFC_Apply(r);
    if (r->blocked)
        return false;
    r->progress = progress;
    r->active = 0;
    for (int i = 0; i < lab->count; i++)
    {
        double t = r->cells[i].progress = local(&r->cells[i], progress, i);
        if (t > 0 && t < 1)
            r->active++;
    }
    return true;
}
