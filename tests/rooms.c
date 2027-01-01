// Compiled with the native renderer probe, sharing engine initialization.
#include <assert.h>
#include "wfc_internal.h"
static unsigned checksum(unsigned h, const void *data, size_t len)
{
    const byte *p = data;
    while (len--)
        h = (h ^ *p++) * 16777619u;
    return h;
}
static unsigned topology(void)
{
    unsigned h = 2166136261u;
#define HASH(x) h = checksum(h, &(x), sizeof(x))
    for (int i = 0; i < numvertexes; i++)
        HASH(vertexes[i]);
    for (int i = 0; i < numlines; i++)
    {
        HASH(lines[i].v1);
        HASH(lines[i].v2);
        HASH(lines[i].frontsector);
        HASH(lines[i].backsector);
        HASH(lines[i].sidenum);
    }
    for (int i = 0; i < numsegs; i++)
        HASH(segs[i]);
    for (int i = 0; i < numsubsectors; i++)
        HASH(subsectors[i]);
    for (int i = 0; i < numnodes; i++)
        HASH(nodes[i]);
#undef HASH
    return checksum(h, blockmaplump, W_LumpLength(W_GetNumForName("BLOCKMAP")));
}

static void mechanical(room_t *r)
{
    for (int step = 0; step < 6; step++)
    {
        for (int i = 0; i < lab->count; i++)
        {
            cell_t *c = &r->cells[i];
            c->next = c->original;
            if (step == 5)
                continue;
            c->next.floor = 0;
            c->next.ceiling = 128 * FRACUNIT;
            if (step == 0 && i == 0)
                c->next.floor = 24 * FRACUNIT;
            if (step == 1 && i == 0)
                c->next.floor = -16 * FRACUNIT;
            if (step == 2 && (i == 0 || i == r->cells[0].neighbor[0]))
                c->next.floor = c->next.ceiling;
            if (step == 3)
            {
                c->next.floor = (int)((c->y - 320) / 240) * 8 * FRACUNIT;
                if (c->x > 0)
                    c->next.ceiling = 192 * FRACUNIT;
                if (c->x < -320)
                    c->next.floor = -8 * FRACUNIT;
            }
        }
        assert(WFC_Apply(r));
        for (int i = 0; i < lab->count; i++)
        {
            cell_t *c = &r->cells[i];
            assert(c->sector->floorheight == c->next.floor &&
                   c->sector->ceilingheight == c->next.ceiling);
        }
        assert(!render(players, -1));
    }
    room_t *a = lab->rooms;
    for (int i = 0; i < lab->count; i++)
    {
        cell_t *c = &a->cells[i];
        c->next = c->current;
        if (c->sector == players->mo->subsector->sector)
            c->next.floor = c->current.ceiling;
    }
    assert(!WFC_Apply(a));
    assert(players->mo->z == 0);
}

int main(int argc, char **argv)
{
    assert(argc >= 3);
    setup(argc, argv);
    if (M_CheckParm("-reject"))
    {
        assert(!lab);
        return 0;
    }
    assert(lab);
    unsigned initial = topology();
    mechanical(&lab->rooms[1]);
    assert(initial == topology());
    printf("ROOMS %d frames %d planes %d walls %d slots %d\n", lab->count, frames, planes, draws,
           slots);
}
