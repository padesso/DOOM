// Compiled with the native renderer probe, sharing engine initialization.
#include <assert.h>
#include <sys/resource.h>
#include "wfc_internal.h"
#include "i_video.h"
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
    for (int i = 0; i < numsides; i++)
        HASH(sides[i].sector);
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
                c->next.floor = (int)((c->y - r->portal) / 240) * 8 * FRACUNIT;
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

static unsigned physicalCells(cell_t *cells, int count)
{
    unsigned h = 1;
    for (int i = 0; i < count; i++)
    {
        cell_t *c = &cells[i];
        sector_t *s = c->sector;
        assert(c->current.floor == s->floorheight && c->current.ceiling == s->ceilingheight &&
               c->current.flat == s->floorpic && c->current.lid == s->ceilingpic &&
               c->current.light == s->lightlevel);
        h = checksum(h, &c->current, sizeof(c->current));
        for (int j = 0; j < s->linecount; j++)
        {
            line_t *l = s->lines[j];
            side_t *side = &sides[l->sidenum[l->backsector == s]];
            assert(side->toptexture == c->current.wall && side->bottomtexture == c->current.wall &&
                   side->midtexture == (l->backsector ? 0 : c->current.wall));
        }
    }
    return h;
}

static unsigned physical(room_t *r) { return physicalCells(r->cells, lab->count); }

static unsigned sampleWave(room_t *r, int i)
{
    assert(WFC_Animate(r, i / 280.));
    unsigned h = physical(r);
    if (!lab->paths)
        return h;
    WFC_MovePaths();
    assert(!lab->pathBlocked);
    unsigned paths = physicalCells(lab->cells + lab->mutableCount, LINKS * PATH_CELLS);
    return checksum(h, &paths, sizeof(paths));
}

static void wave(room_t *r)
{
    unsigned states[281];
    theme_t *t = &lab->themes[2];
    int far = -1, near = -1;
    for (int i = 0; i < lab->count; i++)
    {
        cell_t *c = &r->cells[i];
        if (c->portal)
            near = i;
        if (c->distance[lab->euclidean] == 1)
            far = i;
        assert(c->distance[lab->euclidean] >= 0 && c->distance[lab->euclidean] <= 1);
        c->target = (architecture_t){0, 192 * FRACUNIT, t->flat, t->lid, t->light, t->wall, TALL};
    }
    assert(far >= 0 && near >= 0 && r->cells[near].distance[lab->euclidean] == 0);
    unsigned before = physical(r);
    for (int i = 0; i <= 280; i++)
    {
        states[i] = sampleWave(r, i);
        if (i == 1)
        {
            int first = lab->paths ? near : far, last = lab->paths ? far : near;
            assert(r->cells[first].progress > 0 && r->cells[last].progress == 0);
        }
        if (i % 14 == 0)
            assert(!render(players, -1));
    }
    assert(states[280] != states[0]);
    for (int i = 280; i >= 0; i--)
    {
        assert(sampleWave(r, i) == states[i]);
        if (i % 5 == 1)
            for (int j = 0; j < 5; j++)
            {
                assert(sampleWave(r, i - 1) == states[i - 1]);
                assert(sampleWave(r, i) == states[i]);
            }
    }
    assert(physical(r) == before);
}

static unsigned solution(room_t *r)
{
    unsigned h = 1;
    for (int i = 0; i < lab->count; i++)
        h = checksum(h, &r->cells[i].target, sizeof(architecture_t));
    return h;
}
static void solve(room_t *r)
{
    WFC_Begin(r);
    int n = 0;
    while (r->phase == SOLVING || r->phase == VALIDATING)
    {
        WFC_Solve(r);
        assert(++n <= lab->retries * (lab->count + 2));
    }
}
static void solverTests(room_t *r)
{
    unsigned sample = 0, original = physical(r);
    r->nextProfile = 3;
    r->targetSeed = 731;
    for (int pass = 0; pass < 2; pass++)
    {
        solve(r);
        assert(r->valid);
        if (pass)
            assert(sample == solution(r));
        sample = solution(r);
        for (int i = 0; i < lab->count; i++)
        {
            cell_t *c = &r->cells[i];
            assert(c->mask && !(c->mask & (c->mask - 1)));
            for (int k = 0; k < c->degree; k++)
            {
                cell_t *d = &r->cells[c->neighbor[k]];
                assert(lab->support[c->mask] & d->mask);
                int found = 0;
                for (int j = 0; j < d->degree; j++)
                    found += d->neighbor[j] == i;
                assert(found == 1);
            }
        }
    }
    WFC_Begin(r);
    r->cells[0].mask = 0;
    WFC_Solve(r);
    assert(r->solver.contradictions == 1 && r->solver.attempts == 2);
    lab->connectedMin = 100;
    solve(r);
    assert(!r->valid && r->solver.attempts == lab->retries && r->phase == STABLE);
    assert(physical(r) == original);
    lab->connectedMin = 45;
    int failures = 0, retries = 0;
    double ms = 0, solid = 0, features = 0;
    for (int i = 0; i < 50; i++)
    {
        r->targetSeed = i;
        r->nextProfile = i % PROFILES;
        solve(r);
        ms += r->solver.ms;
        retries += r->solver.attempts - 1;
        solid += r->solver.solid;
        features += r->solver.features;
        failures += !r->valid;
    }
    assert(!failures);
    printf("SOLUTIONS failed %d retries %d mean %.3f ms solid %.1f features %.1f\n", failures,
           retries, ms / 50, solid / 50, features / 50);
    r->valid = false;
    r->phase = STABLE;
}

static int ticks;
static void tick(void)
{
    P_Ticker();
    ticks++;
    assert(players->health == 100 && players->mo->z == 0);
}
static void walkAxis(int x, int y)
{
    mobj_t *mo = players->mo;
    assert(mo->x == x * FRACUNIT || mo->y == y * FRACUNIT);
    while (mo->x != x * FRACUNIT || mo->y != y * FRACUNIT)
    {
        int dx = fmax(-8 * FRACUNIT, fmin(8 * FRACUNIT, x * FRACUNIT - mo->x));
        int dy = fmax(-8 * FRACUNIT, fmin(8 * FRACUNIT, y * FRACUNIT - mo->y));
        assert(P_TryMove(mo, mo->x + dx, mo->y + dy));
        tick();
    }
}

static void walkTo(room_t *r, int depth)
{
    int along = r->sign * (r->portal + depth);
    walkAxis(r->horizontal ? along : 0, r->horizontal ? 0 : along);
}

static void captureView(int index, angle_t angle)
{
    if (!M_CheckParm("-capture"))
        return;
    players->viewz = players->mo->z + VIEWHEIGHT;
    players->mo->angle = angle;
    R_RenderPlayerView(players);
    WFC_Frame();
    char path[40];
    snprintf(path, sizeof(path), "wave-%d.raw", index);
    FILE *file = fopen(path, "wb");
    assert(file);
    assert(fwrite(screens[0], 1, SCREENWIDTH * SCREENHEIGHT, file) == SCREENWIDTH * SCREENHEIGHT);
    fclose(file);
}

static void snapshot(int index) { captureView(index, ANG270); }

extern void D_ProcessEvents(void);

static void press(int key)
{
    event_t ev = {ev_keydown, key, 0, 0};
    D_PostEvent(&ev);
    ev.type = ev_keyup;
    D_PostEvent(&ev);
    D_ProcessEvents();
}

extern int key_strafeleft;
extern void D_Display(void);
static void displayTest(void)
{
    I_InitGraphics();
    singletics = true;
    gametic = 1;
    wipegamestate = GS_LEVEL;
    R_SetViewSize(8, 0);
    for (int i = 0; i < 5; i++)
        D_Display();
    unsigned border = checksum(1, screens[0], SCREENWIDTH * 12);
    unsigned status = checksum(1, screens[0] + SCREENWIDTH * 168, SCREENWIDTH * 32);
    press('n');
    D_Display();
    assert(border != checksum(1, screens[0], SCREENWIDTH * 12));
    press('v');
    D_Display();
    assert(border == checksum(1, screens[0], SCREENWIDTH * 12));
    assert(status == checksum(1, screens[0] + SCREENWIDTH * 168, SCREENWIDTH * 32));
    I_ShutdownGraphics();
}

static void controls(void)
{
    room_t *r = lab->rooms;
    int speed = lab->speed;
    for (int j = 1; j <= lab->roomCount; j++)
    {
        press('u');
        assert(lab->selected == j % lab->roomCount);
    }
    press(',');
    assert(lab->speed == speed);
    press('z');
    assert(lab->speed == speed / 2);
    press('x');
    assert(lab->speed == speed);
    int saved = key_strafeleft;
    key_strafeleft = 'v';
    press('v');
    assert(!lab->diagnostics);
    key_strafeleft = saved;
    demorecording = true;
    press('v');
    demorecording = false;
    assert(!lab->diagnostics);
    press('v');
    assert(lab->diagnostics);
    for (int i = 0; i < 11; i++)
    {
        press('n');
        assert(lab->view == (i + 1) % 11);
        WFC_Frame();
        if (lab->view == 8)
            snapshot(4);
    }
    press('v');
    press('k');
    assert(r->paused);
    int pos = r->position;
    tick();
    assert(pos == r->position);
    press(']');
    tick();
    assert(r->position > pos);
    press('[');
    tick();
    assert(r->position == pos);
    press('h');
    tick();
    assert(!r->paused);
    press('j');
    tick();
    assert(r->position == pos);
    press('j');
}

static void interaction(void)
{
    room_t *r = lab->rooms;
    unsigned before = physical(r);
    walkTo(r, -4);
    assert(r->occupied && r->phase == STABLE);
    walkTo(r, -8);
    assert(!r->occupied && r->phase == SOLVING);
    walkTo(r, 8);
    assert(r->occupied && r->phase == STABLE && !r->valid);
    walkTo(r, -40);
    for (int i = 0; i < 200 && !r->valid; i++)
        tick();
    assert(r->valid);
    unsigned target = solution(r);
    snapshot(0);
    for (int i = 0; i < 100; i++)
        tick();
    controls();
    snapshot(1);
    walkTo(r, 16);
    assert(r->phase == RESTORING);
    for (int i = 0; i < 25; i++)
        tick();
    walkTo(r, -40);
    assert(r->phase == RECONSTRUCTING && solution(r) == target);
    walkTo(r, 40);
    for (int i = 0; i < 280; i++)
        tick();
    snapshot(2);
    assert(r->phase == STABLE && physical(r) == before && r->valid && solution(r) == target);
}
// Exercise every ordered pair without a teleport or a manual wave command.
// The return trip starts a second clock while the first is still advancing.
static void traverse(void)
{
    for (int i = 0; i < lab->roomCount; i++)
    {
        room_t *r = lab->rooms + i;
        assert(r->phase == STABLE && r->occupied);
        unsigned original = physical(r);
        // Leave and reenter through each portal before a commit, including
        // the two X-axis approaches. The next trip must reuse this target.
        walkTo(r, -64);
        for (int k = 0; k < 300 && !r->position; k++)
            tick();
        assert(r->phase == RECONSTRUCTING && r->position > 0);
        unsigned pending = solution(r);
        for (int k = 0; k < 40; k++)
            tick();
        walkTo(r, 16);
        assert(r->phase == RESTORING && r->occupied);
        for (int k = 0; k < 100; k++)
            tick();
        assert(r->phase == STABLE && r->valid && physical(r) == original);
        for (int j = 0; j < lab->roomCount; j++)
        {
            if (i == j)
                continue;
            room_t *other = lab->rooms + j;
            walkTo(r, -4);
            assert(r->occupied && r->phase == STABLE);
            walkTo(r, -8);
            assert(!r->occupied && lab->selected == i);
            if (lab->roomCount == 4 && i == 0 && j == 1)
                assert(r->nextProfile >= lab->roomCount);
            walkAxis(0, 0);
            walkTo(other, 16);
            assert(other->occupied && r->phase == RECONSTRUCTING && r->position > 0);
            assert(physical(r) != original && !r->blocked);
            unsigned target = solution(r);
            if (pending)
            {
                assert(target == pending);
                pending = 0;
            }
            assert(!render(players, -1));
            walkTo(other, -8);
            assert(lab->selected == j && !other->occupied);
            walkAxis(0, 0);
            // At high density a retry can still be solving at the junction.
            for (int k = 0; k < 300 && !other->position; k++)
                tick();
            assert(other->phase == RECONSTRUCTING && other->position > 0);
            boolean metric = lab->euclidean;
            press('b');
            assert(metric == lab->euclidean);
            assert(!render(players, -1));
            walkTo(r, 16);
            assert(r->occupied && lab->selected == j);
            for (int k = 0; k < 400; k++)
                tick();
            assert(other->phase == STABLE && !other->valid);
            assert(physical(other) == solution(other));
            assert(r->phase == STABLE && physical(r) == (r->valid ? original : target));
            original = physical(r);
        }
        if (i + 1 < lab->roomCount)
        {
            walkAxis(0, 0);
            walkTo(r + 1, 16);
            for (int k = 0; k < 400; k++)
                tick();
        }
    }
    printf("TRAVERSAL %d directed routes passed\n", lab->roomCount * (lab->roomCount - 1));
}
static void checkPath(int k, boolean openBay)
{
    assert(!lab->pathBlocked);
    cell_t *cells = lab->cells + lab->mutableCount + k * PATH_CELLS;
    for (int i = 0; i < PATH_CELLS; i++)
    {
        cell_t *c = cells + i;
        sector_t *s = c->sector;
        assert(c->current.floor == s->floorheight && c->current.ceiling == s->ceilingheight);
        assert(c->lane ? s->floorheight == 0 : s->floorheight > (16 + 24) * FRACUNIT);
        if (openBay)
        {
            assert(s->ceilingheight >= 176 * FRACUNIT);
            assert(c->lane || s->floorheight == (i / 3 % 2 ? 64 : 48) * FRACUNIT);
        }
        else
        {
            assert(s->ceilingheight == 128 * FRACUNIT);
            assert(c->lane || s->floorheight == s->ceilingheight);
        }
    }
}

static unsigned randomState = 12345;
static unsigned randomTest(void)
{
    randomState = randomState * 1103515245u + 12345u;
    return randomState >> 8;
}

// Simulate leaving a 16-unit platform at maximum horizontal speed. The
// engine compares the step to the falling player's z, not the aisle floor.
static void runningApproach(room_t *a)
{
    mobj_t *mo = players->mo;
    fixed_t x = mo->x, y = mo->y;
    assert(P_TryMove(mo, (a->cx + 144) * FRACUNIT, (a->cy + 576) * FRACUNIT));
    mo->z = 16 * FRACUNIT;
    mo->momy = MAXMOVE;
    for (int t = 0; t < 10; t++)
    {
        P_MobjThinker(mo);
        assert(mo->floorz == 0 && mo->y <= (a->cy + 640) * FRACUNIT - mo->radius);
    }
    assert(mo->z == 0 && mo->y > (a->cy + 600) * FRACUNIT);
    mo->momx = mo->momy = 0;
    assert(P_TryMove(mo, x, y));
}

static void circuit(void)
{
    // A single continuous walk visits every link in both directions.
    const char *route = "ABCDEBEFAFEDCBA";
    for (int step = 0; route[step + 1]; step++)
    {
        int from = route[step] - 'A', to = route[step + 1] - 'A';
        room_t *a = lab->rooms + from, *b = lab->rooms + to;
        int dx = (b->cx - a->cx) / 1664, dy = (b->cy - a->cy) / 1664;
        int link = 0;
        while (link < LINKS && !(WFC_Links[link][0] == from && WFC_Links[link][1] == to) &&
               !(WFC_Links[link][1] == from && WFC_Links[link][0] == to))
            link++;
        assert(link < LINKS && a->occupied && a->phase == STABLE);
        unsigned before = physical(a);
        walkAxis(a->cx + dx * 644, a->cy + dy * 644);
        assert(a->occupied);
        checkPath(link, false);
        walkAxis(a->cx + dx * 664, a->cy + dy * 664);
        if (!step)
            captureView(5, ANG90);
        assert(!a->occupied && lab->selected == from);
        for (int i = 0; i < 480 && a->progress < .4; i++)
        {
            tick();
            if (i % 14 == 0)
                assert(!render(players, -1));
        }
        assert(a->phase == RECONSTRUCTING && a->progress >= .4 && !a->blocked);
        checkPath(link, true);
        if (!step)
            captureView(6, ANG90);
        unsigned target = solution(a);
        // A raised side bay must not admit a player who could be trapped.
        mobj_t *mo = players->mo;
        assert(!P_TryMove(mo, mo->x + dy * 96 * FRACUNIT, mo->y + dx * 96 * FRACUNIT));
        if (!step)
            runningApproach(a);
        // Reenter the same doorway and require an exact physical restoration.
        walkAxis(a->cx + dx * 608, a->cy + dy * 608);
        assert(a->occupied && a->phase == RESTORING);
        for (int i = 0; i < 400 && a->position; i++)
            tick();
        assert(a->valid && a->phase == STABLE && physical(a) == before);
        checkPath(link, false);
        // Resume the same target after partial reversals on every route.
        int turns = 1 + randomTest() % 3;
        for (int i = 0; i < turns; i++)
        {
            walkAxis(a->cx + dx * 664, a->cy + dy * 664);
            int stop = 35 + randomTest() % 180;
            for (int j = 0; j < 280 && a->progress < stop / 280.; j++)
                tick();
            assert(a->progress >= stop / 280. && solution(a) == target);
            double peak = a->progress;
            walkAxis(a->cx + dx * 608, a->cy + dy * 608);
            int wait = randomTest() % 65;
            while (wait--)
                tick();
            assert(a->progress < peak && a->valid && solution(a) == target);
        }
        for (int i = 0; i < 300 && a->position; i++)
            tick();
        assert(a->phase == STABLE && physical(a) == before);
        walkAxis(b->cx - dx * 616, b->cy - dy * 616);
        assert(b->occupied && a->phase == RECONSTRUCTING && solution(a) == target);
        for (int i = 0; i < 420 && a->phase != STABLE; i++)
        {
            tick();
            if (!step && i == 70)
                captureView(7, ANG270);
        }
        assert(a->phase == STABLE && physical(a) == target && !a->valid);
        checkPath(link, false);
        if (!step)
            captureView(8, ANG270);
        walkAxis(b->cx, b->cy);
    }

    // A fast double-back sends opposing waves through A-B.
    room_t *a = lab->rooms, *b = a + 1;
    walkAxis(b->cx, b->cy - 616);
    assert(b->occupied && a->phase == RECONSTRUCTING);
    walkAxis(a->cx, a->cy + 616);
    assert(a->phase == RESTORING && b->phase == RECONSTRUCTING);
    assert(lab->selected == 1);
    // Neither direction may close a bay while the other still holds it open.
    for (int i = 0; i < 90; i++)
        tick();
    checkPath(0, true);
    for (int i = 0; i < 400; i++)
        tick();
    assert(a->phase == STABLE && a->valid && b->phase == STABLE && !b->valid);
    for (int j = 0; j < LINKS; j++)
        checkPath(j, false);
    printf("PATHS 14 directed crossings, reversals and overlapping clocks passed\n");
}

static void cycles(int count, unsigned initial)
{
    long warm = 0;
    int start = ticks;
    clock_t cpu = clock(), rendered = elapsed;
    double ms = 0;
    int retries = 0;
    for (int cycle = 0; cycle < count; cycle++)
    {
        int j = cycle % lab->roomCount;
        room_t *r = lab->rooms + j;
        if (cycle)
            walkAxis(0, 0);
        walkTo(r, 160);
        assert(r->occupied);
        walkTo(r, -64);
        for (int i = 0; i < 600 && !r->valid; i++)
            tick();
        assert(r->valid);
        ms += r->solver.ms;
        retries += r->solver.attempts - 1;
        unsigned target = solution(r);
        int turns = 1 + randomTest() % 4;
        for (int rev = 0; rev < turns; rev++)
        {
            int stop = 30 + randomTest() % 210;
            int limit = 300;
            while (r->position < stop * lab->down * 4)
            {
                assert(--limit > 0);
                tick();
            }
            walkTo(r, 16);
            int wait = randomTest() % 70;
            while (wait--)
                tick();
            walkTo(r, -64);
            assert(r->valid && solution(r) == target);
        }
        for (int i = 0; i < 300 && r->phase != COMMITTED; i++)
        {
            tick();
            if ((cycle < 4 && i % 7 == 0) || i == 70)
                assert(!render(players, -1));
        }
        assert(r->phase == COMMITTED && physical(r) == target);
        if (!cycle)
            snapshot(3);
        assert(topology() == initial);
        if (cycle == 99 || cycle == 999)
        {
            struct rusage rss;
            assert(!getrusage(RUSAGE_SELF, &rss));
            if (cycle == 99)
                warm = rss.ru_maxrss;
            else
                assert(rss.ru_maxrss - warm < 2 * 1024 * 1024);
            printf("MEMORY %d %ld bytes peak RSS\n", cycle + 1, rss.ru_maxrss);
        }
        for (int i = lab->mutableCount; i < numsectors; i++)
        {
            cell_t *c = &lab->cells[i];
            sector_t *s = c->sector;
            assert(s->floorheight == 0 && s->ceilingheight == 128 * FRACUNIT &&
                   s->lightlevel == 192 && s->floorpic == c->original.flat &&
                   s->ceilingpic == c->original.lid);
        }
        for (int i = 0; i < 5; i++)
            tick();
        assert(r->phase == STABLE && !r->occupied);
    }
    double sim = 1000. * (clock() - cpu - (elapsed - rendered)) / CLOCKS_PER_SEC;
    printf("STRESS %d cycles %d ticks %.3f us/tick %.3f ms/solve retries %d %zu bytes %.3f ms "
           "render CPU total\n",
           count, ticks - start, 1000 * sim / (ticks - start), ms / count, retries, sizeof(*lab),
           1000. * elapsed / CLOCKS_PER_SEC);
}

int main(int argc, char **argv)
{
    assert(argc >= 3);
    setup(argc, argv);
    if (M_CheckParm("-baseline"))
    {
        assert(!lab && !WFC_Key('v'));
        fixed_t x = players->mo->x, y = players->mo->y;
        players->cmd.forwardmove = 25;
        for (int i = 0; i < 35; i++)
            P_Ticker();
        assert(x != players->mo->x || y != players->mo->y);
        assert(!render(players, -1));
        puts("BASELINE IWAD movement and eight headings passed");
        return 0;
    }
    if (M_CheckParm("-reject"))
    {
        assert(!lab);
        return 0;
    }
    assert(lab);
    assert(lab->count <= CAP);
    for (int i = 0; i < PROFILES; i++)
        assert(lab->themes[i].lid != skyflatnum);
    G_LoadGame("invalid.dsg");
    assert(gameaction != ga_loadgame);
    unsigned initial = topology();
    if (M_CheckParm("-paths"))
    {
        assert(lab->paths && lab->roomCount == 6);
        wave(&lab->rooms[1]);
        circuit();
        assert(topology() == initial);
        return 0;
    }
    if (M_CheckParm("-traverse"))
    {
        assert(lab->roomCount == (M_CheckParm("-legacy") ? 2 : 4));
        traverse();
        assert(initial == topology());
        return 0;
    }
    mechanical(&lab->rooms[1]);
    wave(&lab->rooms[1]);
    solverTests(lab->rooms + 1);
    interaction();
    cycles(M_CheckParm("-stress") ? 1000 : 10, initial);
    displayTest();
    assert(initial == topology());
    printf("ROOMS %d frames %d planes %d walls %d slots %d\n", lab->count, frames, planes, draws,
           slots);
}
