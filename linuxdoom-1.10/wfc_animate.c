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
    // Conservative swept footprint. Keep every overlapping and neighboring
    // sector stationary, including at shared vertices and on rollback.
    for (int i = 0; i < lab->count; i++)
    {
        cell_t *c = &r->cells[i];
        if (!moves(c))
            continue;
        sector_t *s = c->sector;
        fixed_t pad = mo->radius + MAXMOVE;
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
    // T_MovePlane checks one plane at a time. Stage the complete tick before
    // P_ChangeSector so clipping always sees both planes of every neighbor.
    for (int i = 0; i < lab->count; i++)
    {
        cell_t *c = &r->cells[i];
        if (moves(c))
        {
            c->sector->floorheight = c->next.floor;
            c->sector->ceilingheight = c->next.ceiling;
        }
    }
    for (int i = 0; i < lab->count; i++)
    {
        cell_t *c = &r->cells[i];
        if (moves(c) && P_ChangeSector(c->sector, false))
        {
            for (int j = 0; j < lab->count; j++)
                if (moves(&r->cells[j]))
                    writeState(&r->cells[j], r->cells[j].current);
            for (int j = 0; j < lab->count; j++)
                if (moves(&r->cells[j]))
                    P_ChangeSector(r->cells[j].sector, false);
            return false;
        }
    }
    for (int i = 0; i < lab->count; i++)
    {
        cell_t *c = &r->cells[i];
        if (memcmp(&c->current, &c->next, sizeof(c->next)))
            writeState(c, c->next);
        c->current = c->next;
    }
    return true;
}
