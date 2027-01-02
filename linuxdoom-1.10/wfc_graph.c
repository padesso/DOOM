#include "i_system.h"
// DLAB002 is an index over the *compiled* map. Never trust record counts,
// pointer offsets, resource IDs or graph links supplied by the extension.
#include "m_argv.h"
#include "w_wad.h"
#include "wfc_internal.h"
#include "z_zone.h"

lab_t *lab;
int WFC_Active(void) { return lab != NULL; }

static unsigned word(const byte *p) { return p[0] + 256u * p[1]; }
static uint32_t number(const byte *p) { return word(p) + (word(p + 2) << 16); }
static uint32_t digest(uint32_t h, const byte *data, int n)
{
    for (int i = 0; i < n; i++)
        h = (h ^ data[i]) * 16777619u;
    return h;
}

static boolean theme(theme_t *t, const byte *p)
{
    if (p[0] != 'E' || p[1] < '1' || p[1] > '4' || p[2] != 'M' || p[3] < '1' || p[3] > '9')
        return false;
    memcpy(t->name, p, 4);
    t->light = p[4];
    t->rise = p[5];
    t->mass = p[6];
    if (t->light < 144 || t->light > 208 || t->rise < 8 || t->rise > 12 || t->mass < 4 ||
        t->mass > 14)
        return false;
    int *out[] = {&t->flat, &t->lid, &t->alt, &t->liquid, &t->wall, &t->accent};
    for (int i = 0; i < 6; i++)
    {
        char name[9] = {0};
        for (int j = 0; j < 8; j++)
            if (p[8 + 8 * i + j] > 127)
                return false;
        memcpy(name, p + 8 + 8 * i, 8);
        if (i < 4)
        {
            int id = W_CheckNumForName(name);
            if (id < firstflat || id >= W_GetNumForName("F_END") || W_LumpLength(id) < 4096)
                return false;
            *out[i] = id - firstflat;
        }
        else
        {
            int id = R_CheckTextureNumForName(name);
            if (id <= 0 || textureheight[id] != 128 * FRACUNIT)
                return false;
            *out[i] = id;
        }
    }
    return t->lid != skyflatnum;
}

static boolean geometry(cell_t *c, const room_t *r)
{
    sector_t *s = c->sector;
    if (s->ceilingpic == skyflatnum || s->special || s->tag || s->specialdata || s->linecount < 3)
        return false;
    double sum = 0;
    for (int k = 0; k < s->linecount; k++)
    {
        line_t *l = s->lines[k];
        int side = l->backsector == s;
        vertex_t *a = side ? l->v2 : l->v1, *b = side ? l->v1 : l->v2;
        double x = a->x / FRACUNIT, y = a->y / FRACUNIT, u = b->x / FRACUNIT, v = b->y / FRACUNIT;
        if (!k || x < c->left)
            c->left = x;
        if (!k || x > c->right)
            c->right = x;
        if (!k || y < c->bottom)
            c->bottom = y;
        if (!k || y > c->top)
            c->top = y;
        double cross = u * y - x * v;
        sum += cross;
        c->x += (x + u) * cross;
        c->y += (y + v) * cross;
        c->perimeter += hypot(x - u, y - v);
        if (r && (fabs(WFC_Across(r, x, y)) > 640 || WFC_Outward(r, x, y) < r->portal ||
                  WFC_Outward(r, x, y) > r->portal + 1280))
            return false;
        side_t *wall = &sides[l->sidenum[side]];
        if (!k)
            c->current.wall = wall->toptexture;
        if (!c->current.wall || wall->toptexture != c->current.wall ||
            wall->bottomtexture != c->current.wall ||
            wall->midtexture != (l->backsector ? 0 : c->current.wall))
            return false;
    }
    if (sum <= 0)
        return false;
    c->x /= 3 * sum;
    c->y /= 3 * sum;
    c->area = sum / 2;
    c->current.floor = s->floorheight;
    c->current.ceiling = s->ceilingheight;
    c->current.flat = s->floorpic;
    c->current.lid = s->ceilingpic;
    c->current.light = s->lightlevel;
    c->original = c->current;
    return !c->lane || (!s->floorheight && s->ceilingheight == 128 * FRACUNIT);
}

enum
{
    MAX_EDGES = 4096
};

static int metadataBytes(int cells, int edges)
{
    return 20 + 56 * PROFILES + 4 * cells + 8 * edges;
}

static const char *parse(int map, const byte *data, int len)
{
    if (len < 20 || (memcmp(data, "V002", 4) && memcmp(data, "V003", 4) && memcmp(data, "V004", 4)))
        return "unknown reconstruction layout";
    lab->paths = data[3] == '4';
    int rooms = lab->paths ? 6 : data[3] == '3' ? 4 : 2;
    int n = word(data + 8);
    int mutable = rooms * n;
    int total = mutable + (lab->paths ? LINKS * PATH_CELLS : rooms + 1);
    if (n < 32 || n > (lab->paths ? 128 : CAP) || total > MAX_CELLS || numsectors != total ||
        word(data + 10) != numsectors || word(data + 12) != numlines ||
        word(data + 14) != PROFILES || numlines > MAX_EDGES ||
        len != metadataBytes(numsectors, numlines))
        return "invalid counts or length";
    uint32_t h = 2166136261u;
    for (int i = 1; i <= ML_BLOCKMAP; i++)
    {
        int size = W_LumpLength(map + i);
        if (size < 0 || size > 262144)
            return "map lump too large";
        byte *buf = malloc(size);
        if (!buf)
            return "out of memory";
        W_ReadLump(map + i, buf);
        h = digest(h, buf, size);
        free(buf);
    }
    if (digest(h, data, len - 4) != number(data + len - 4))
        return "map or metadata checksum mismatch";
    const byte *p = data + 16;
    lab->count = n;
    lab->roomCount = rooms;
    lab->mutableCount = mutable;
    for (int i = 0; i < PROFILES; i++, p += 56)
        if (!theme(&lab->themes[i], p))
            return "invalid theme or missing IWAD material";
    for (int j = 0; j < rooms; j++)
    {
        room_t *r = &lab->rooms[j];
        r->cells = lab->cells + j * n;
        r->profile = r->index = j;
        r->horizontal = j >= 2;
        r->sign = (j == 0 || j == 3) ? -1 : 1;
        r->portal = rooms == 4 ? 704 : 320;
        r->seed = number(data + 4);
        r->selection = -1;
    }
    if (lab->paths)
        WFC_PathLayout();
    for (int i = 0; i < numsectors; i++, p += 4)
    {
        int id = word(p);
        if (id >= numsectors || lab->owner[id] || p[2] >= ROLES || p[3] > 1)
            return "invalid sector mapping";
        lab->owner[id] = i + 1;
        cell_t *c = &lab->cells[i];
        c->sector = &sectors[id];
        c->lane = p[3];
        c->current.role = p[2];
        if (!geometry(c, i < mutable ? &lab->rooms[i / n] : NULL))
            return "unexpected sector bounds, special or sidedef";
        if (i < mutable)
        {
            fixed_t f = c->current.floor, h = c->current.ceiling;
            if ((c->lane && p[2] != OPEN) ||
                !((p[2] == OPEN && f == 0 && h == 128 * FRACUNIT) ||
                  (p[2] == SOLID && f == 16 * FRACUNIT && h == f) ||
                  (p[2] == PLATFORM && f == 16 * FRACUNIT && h == 128 * FRACUNIT) ||
                  (p[2] == RECESSED && f == -8 * FRACUNIT && h == 128 * FRACUNIT) ||
                  (p[2] == TALL && f == 0 && h == 192 * FRACUNIT)))
                return "initial role or plane mismatch";
        }
        else if (lab->paths)
        {
            if (!WFC_PathCell(i - mutable, c))
                return "invalid path section";
        }
        else
        {
            int arm = i - mutable;
            int half = rooms == 4 ? 224 : 192;
            int left = -224, right = 224, bottom = -half, top = half;
            if (arm < rooms)
            {
                room_t *r = &lab->rooms[arm];
                int lo = r->sign > 0 ? half : -r->portal;
                int hi = r->sign > 0 ? r->portal : -half;
                if (r->horizontal)
                {
                    left = lo;
                    right = hi;
                }
                else
                {
                    bottom = lo;
                    top = hi;
                }
            }
            if (!c->lane || c->current.role != OPEN || c->left != left || c->right != right ||
                c->bottom != bottom || c->top != top || c->area != (right - left) * (top - bottom))
                return "invalid observation zone";
        }
    }
    boolean seen[MAX_EDGES] = {0};
    int spans[MAX_ROOMS] = {0}, junction[MAX_ROOMS] = {0};
    for (int i = 0; i < numlines; i++, p += 8)
    {
        int id = word(p), a = word(p + 2), b = word(p + 4);
        if (id >= numlines || seen[id] || a >= numsectors || (b != 65535 && b >= numsectors))
            return "invalid edge index";
        seen[id] = true;
        line_t *l = &lines[id];
        if (l->special || l->tag || l->flags != (b == 65535 ? 1 : 4) ||
            l->frontsector != lab->cells[a].sector ||
            l->backsector != (b == 65535 ? NULL : lab->cells[b].sector))
            return "edge does not match map";
        boolean portal = b != 65535 && a < mutable && b >= mutable;
        if (b != 65535 && a >= mutable && b < mutable)
            return "reversed portal side";
        if (word(p + 6) != portal)
            return "wrong portal flag";
        if (lab->paths && (a >= mutable || portal))
        {
            if (!WFC_PathEdge(a, b, l))
                return "invalid path connection";
            if (portal)
            {
                lab->cells[a].portal = true;
                spans[a / n] += (abs(l->dx) + abs(l->dy)) / FRACUNIT;
            }
        }
        else if (portal)
        {
            room_t *r = &lab->rooms[a / n];
            if (b != mutable + r->index || !lab->cells[a].lane ||
                WFC_Outward(r, l->v1->x / FRACUNIT, l->v1->y / FRACUNIT) != r->portal ||
                WFC_Outward(r, l->v2->x / FRACUNIT, l->v2->y / FRACUNIT) != r->portal)
                return "invalid portal";
            spans[r->index] += abs(r->horizontal ? l->dy : l->dx) / FRACUNIT;
            lab->cells[a].portal = true;
        }
        else if (b != 65535 && a >= mutable)
        {
            if (a >= mutable + rooms || b != mutable + rooms)
                return "invalid hub edge";
            room_t *r = &lab->rooms[a - mutable];
            if ((r->horizontal ? l->dx : l->dy) != 0)
                return "misaligned hub edge";
            junction[r->index] += abs(r->horizontal ? l->dy : l->dx) / FRACUNIT;
        }
        else if (b != 65535)
        {
            if (b / n != a / n || a == b)
                return "cross-room edge";
            cell_t *x = &lab->cells[a], *y = &lab->cells[b];
            if (x->degree >= DEGREE || y->degree >= DEGREE)
                return "cell degree exceeds budget";
            x->neighbor[x->degree++] = b % n;
            y->neighbor[y->degree++] = a % n;
        }
    }
    if (lab->paths)
    {
        for (int k = 0; k < LINKS; k++)
            for (int end = 0; end < 2; end++)
                junction[WFC_Links[k][end]] += 448;
    }
    for (int i = 0; i < rooms; i++)
        if (spans[i] != junction[i] || (!lab->paths && spans[i] != 448))
            return "incomplete room connection";
    return NULL;
}

static boolean distances(room_t *r);
void WFC_Load(int map)
{
    free(lab);
    lab = NULL;
    if (!M_CheckParm("-reconstruct") || netgame || map != W_CheckNumForName("E1M1"))
        return;
    int index = W_CheckNumForName("DLAB002");
    if (index != map + ML_BLOCKMAP + 1 || W_LumpLength(index) < 20 ||
        W_LumpLength(index) > metadataBytes(MAX_CELLS, MAX_EDGES) ||
        lumpinfo[index].handle != lumpinfo[map].handle)
    {
        fprintf(stderr, "DLAB002 disabled: expected bounded lump after E1M1 BLOCKMAP\n");
        return;
    }
    lab = calloc(1, sizeof(*lab));
    if (!lab)
        return;
    const char *error = parse(map, W_CacheLumpNum(index, PU_STATIC), W_LumpLength(index));
    Z_ChangeTag(lumpcache[index], PU_CACHE);
    for (int j = 0; !error && j < lab->roomCount; j++)
    {
        if (!distances(&lab->rooms[j]))
            error = "missing portal or disconnected graph";
        else if (!WFC_Grid(&lab->rooms[j]))
            error = "navigation tile capacity or lane mismatch";
    }
    if (error)
    {
        fprintf(stderr, "DLAB002 disabled: %s\n", error);
        free(lab);
        lab = NULL;
        return;
    }
    WFC_Rules();
    lab->width = .20;
    lab->dark = true;
    WFC_Configure();
}

// Multi-source Dijkstra over the complete substrate, including closed cells.
// The quadratic scan runs once per room and is bounded by CAP.
static boolean distances(room_t *r)
{
    boolean done[CAP] = {0};
    for (int i = 0; i < lab->count; i++)
    {
        cell_t *c = &r->cells[i];
        c->distance[0] = c->portal ? 0 : INFINITY;
        c->distance[1] = c->portal    ? 0
                         : lab->paths ? WFC_PathDistance(r, c)
                                      : hypot(fmax(0, fabs(WFC_Across(r, c->x, c->y)) - 224),
                                              WFC_Outward(r, c->x, c->y) - r->portal);
    }
    for (int i = 0; i < lab->count; i++)
    {
        int best = -1;
        for (int j = 0; j < lab->count; j++)
            if (!done[j] && (best < 0 || r->cells[j].distance[0] < r->cells[best].distance[0]))
                best = j;
        cell_t *c = &r->cells[best];
        if (!isfinite(c->distance[0]))
            return false;
        done[best] = true;
        for (int k = 0; k < c->degree; k++)
        {
            cell_t *d = &r->cells[c->neighbor[k]];
            d->distance[0] = fmin(d->distance[0], c->distance[0] + hypot(c->x - d->x, c->y - d->y));
        }
    }
    for (int mode = 0; mode < 2; mode++)
    {
        double maximum = 0;
        for (int i = 0; i < lab->count; i++)
            maximum = fmax(maximum, r->cells[i].distance[mode]);
        if (maximum <= 0)
            return false;
        for (int i = 0; i < lab->count; i++)
            r->cells[i].distance[mode] /= maximum;
    }
    return true;
}
