// Optional development views only. Never used to render the wave.
#include "wfc_internal.h"
#include "i_system.h"
#include "v_video.h"
#include <stdarg.h>

extern visplane_t visplanes[], *lastvisplane;
extern void M_WriteText(int x, int y, char *string);
enum
{
    BLUE = 200,
    GREEN = 114,
    AMBER = 232,
    RED = 176,
    GRAY = 99,
    WHITE = 4
};

static void label(int x, int y, const char *fmt, ...)
{
    char text[96];
    va_list args;
    va_start(args, fmt);
    vsnprintf(text, sizeof(text), fmt, args);
    va_end(args);
    M_WriteText(x, y, text);
}
static void pixel(int x, int y, int color)
{
    if ((unsigned)x < SCREENWIDTH && (unsigned)y < SCREENHEIGHT)
        screens[0][y * SCREENWIDTH + x] = color;
}
static void segment(int x, int y, int u, int v, int color)
{
    int n = abs(x - u) + abs(y - v);
    for (int i = 0; i < n; i++)
        pixel(x + (u - x) * i / n, y + (v - y) * i / n, color);
    pixel(u, v, color);
}
static void number(int x, int y, int id)
{
    static const unsigned digits[] = {0x7b6f, 0x2492, 0x73e7, 0x73cf, 0x5bc9,
                                      0x79cf, 0x79ef, 0x7249, 0x7bef, 0x7bcf};
    x += id >= 1000 ? 6 : id >= 100 ? 4 : id >= 10 ? 2 : 0;
    do
    {
        for (int i = 0; i < 15; i++)
            pixel(x + 1 - i % 3, y + 2 - i / 3, digits[id % 10] & (1 << i) ? WHITE : 0);
        x -= 4;
    } while ((id /= 10));
}

static int color(cell_t *c, room_t *r)
{
    static const int roles[] = {110, RED, 180, 124, 112, 206, 200, 66, 232, 160};
    switch (lab->view)
    {
    case 1:
        return BLUE + (int)c->original.role;
    case 4:
        return BLUE + (int)(14 * (1 - c->distance[lab->euclidean]));
    case 5:
        return !c->mask ? GRAY : AMBER + (int)(7 * c->entropy / log(ROLES));
    case 6:
        return roles[c->current.role];
    case 7:
        return r->valid ? roles[c->target.role] : GRAY;
    case 8:
        return r->blocked ? RED : c->progress >= 1 ? GREEN : c->progress > 0 ? AMBER : BLUE;
    case 9:
        return c->lane ? GREEN : GRAY;
    case 10:
        return !r->valid ? GRAY : c->reachable ? GREEN : RED;
    default:
        return BLUE;
    }
}
static int sx(room_t *r, int x, int y) { return 84 + (int)WFC_Across(r, x, y) / 8; }
static int sy(room_t *r, int x, int y) { return 176 - ((int)WFC_Outward(r, x, y) - r->portal) / 8; }
static void diagram(room_t *r)
{
    static const char *names[] = {"",         "ORIGINAL",  "CELL IDS", "NEIGHBORS",
                                  "DISTANCE", "ENTROPY",   "CURRENT",  "TARGET",
                                  "WAVE",     "CLEARANCE", "TRAVERSAL"};
    memset(screens[0], 0, SCREENWIDTH * SCREENHEIGHT);
    label(4, 3, "%c  %s", 'A' + r->index, names[lab->view]);
    for (int j = 0; j < TILES; j++)
    {
        int x = 4 + (j % GRID) * 2, y = 174 - (j / GRID) * 2;
        int value = color(&r->cells[r->tiles[j].center], r);
        for (int k = 0; k < 4; k++)
            pixel(x + k % 2, y + k / 2, value);
    }
    for (int i = 0; i < lab->count; i++)
    {
        cell_t *c = &r->cells[i];
        sector_t *s = c->sector;
        for (int k = 0; k < s->linecount; k++)
        {
            line_t *l = s->lines[k];
            segment(sx(r, l->v1->x / FRACUNIT, l->v1->y / FRACUNIT),
                    sy(r, l->v1->x / FRACUNIT, l->v1->y / FRACUNIT),
                    sx(r, l->v2->x / FRACUNIT, l->v2->y / FRACUNIT),
                    sy(r, l->v2->x / FRACUNIT, l->v2->y / FRACUNIT), 0);
        }
    }
    for (int i = 0; i < lab->count; i++)
    {
        cell_t *c = &r->cells[i];
        int x = sx(r, c->x, c->y), y = sy(r, c->x, c->y);
        if (lab->view == 2)
            number(x, y, i + r->index * lab->count);
        if (lab->view == 3)
            for (int k = 0; k < c->degree; k++)
            {
                cell_t *d = &r->cells[c->neighbor[k]];
                segment(x, y, sx(r, d->x, d->y), sy(r, d->x, d->y), WHITE);
            }
    }
    if (lab->paths)
    {
        for (int k = 0; k < LINKS; k++)
        {
            int a = WFC_Links[k][0], b = WFC_Links[k][1];
            if (r->index != a && r->index != b)
                continue;
            room_t *other = &lab->rooms[r->index == a ? b : a];
            int dx = (other->cx - r->cx) / 1664, dy = (other->cy - r->cy) / 1664;
            int x = 84 + dx * 80, y = 96 - dy * 80;
            segment(x - 12 * dy, y - 12 * dx, x + 12 * dy, y + 12 * dx, GREEN);
        }
    }
    else
        segment(56, 177, 112, 177, GREEN);
    label(4, 184, "N VIEW   U ROOM   V EXIT");
}
int WFC_Frame(void)
{
    if (!lab || !lab->diagnostics)
        return 0;
    static const char *phases[] = {"STABLE",  "RELEASED",  "SOLVING",  "VALIDATING",
                                   "BUILD +", "RESTORE -", "COMMITTED"};
    static int frames, start, fps;
    int now = I_GetTime();
    if (now - start >= TICRATE)
    {
        fps = frames * TICRATE / (now - start);
        frames = 0;
        start = now;
    }
    frames++;
    room_t *r = &lab->rooms[lab->selected];
    solver_t *v = &r->solver;
    if (lab->view)
        diagram(r);
    int x = lab->view ? 170 : 3;
    int id = lab->owner[players[consoleplayer].mo->subsector->sector - sectors] - 1;
    if (lab->paths && id >= lab->mutableCount)
    {
        const int *ends = WFC_Links[(id - lab->mutableCount) / PATH_CELLS];
        label(x, 3, "PATH %c-%c  ROOM %c", 'A' + ends[0], 'A' + ends[1], 'A' + r->index);
    }
    else
        label(x, 3, "IN %c  ROOM %c", id < lab->mutableCount ? 'A' + id / lab->count : '-',
              'A' + r->index);
    label(x, 15, "%s %d%%", phases[r->phase], (int)(100 * r->progress));
    label(x, 27, "%s %s", lab->themes[r->profile].name, lab->themes[r->nextProfile].name);
    label(x, 39, "S %u", r->seed);
    label(x, 51, "T %u", r->targetSeed);
    label(x, 63, "%d ACTIVE %s", r->active,
          (r->blocked || lab->pathBlocked) ? "BLOCK"
          : r->paused                      ? "PAUSE"
                                           : "");
    label(x, 75, "WFC %d C %d", v->decisions, v->contradictions);
    label(x, 87, "TRY %d %.2f MS", v->attempts, v->ms);
    label(x, 99, "%d FPS  VP %ld", fps, (long)(lastvisplane - visplanes));
    label(x, 111, "DS %ld OP %ld", (long)(ds_p - drawsegs), (long)(lastopening - openings));
    label(x, 123, "%s %.2fX", lab->euclidean ? "DIRECT" : "GRAPH", lab->speed / 4.);
    label(x, 135, "NEXT %s", r->selection < 0 ? "AUTO" : lab->themes[r->selection].name);
    label(x, 147, "FLOOR %.0f%%", v->connected);
    if (v->failure)
        label(x, 159, "%s", v->failure);
    return 1;
}
