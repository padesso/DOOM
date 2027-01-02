// One integral clock per room. The product of both durations is a common
// denominator, so equal forward/backward intervals cancel without drift.
#include "wfc_internal.h"
#include "m_argv.h"
#include "i_system.h"

static double option(char *key, double value, double minimum, double maximum)
{
    int i = M_CheckParm(key);
    if (!i)
        return value;
    if (i + 1 >= myargc)
        I_Error("%s requires a number", key);
    char *end;
    double x = strtod(myargv[i + 1], &end);
    if (*end || end == myargv[i + 1] || !isfinite(x) || x < minimum || x > maximum)
        I_Error("%s must be between %g and %g", key, minimum, maximum);
    return x;
}

void WFC_Configure(void)
{
    lab->up = lround(TICRATE * option("-buildtime", 8, .5, 120));
    lab->down = lround(TICRATE * option("-restoretime", 8, .5, 120));
    lab->end = lab->up * lab->down * 4;
    lab->speed = 4;
    lab->width = option("-band", .2, .02, 2);
    lab->jitter = option("-jitter", 0, 0, .5);
    lab->euclidean = M_CheckParm("-euclidean") != 0;
    lab->retain = M_CheckParm("-retain") != 0;
    lab->discard = M_CheckParm("-discard") != 0;
    lab->trace = M_CheckParm("-wfclog") != 0;
    lab->diagnostics = M_CheckParm("-diagnostics") != 0;
    lab->budget = option("-decisions", lab->budget, 1, 64);
    lab->retries = option("-attempts", lab->retries, 1, 32);
    lab->solidMax = option("-solidmax", lab->solidMax, 0, 100);
    lab->openMin = option("-openmin", lab->openMin, 0, 100);
    lab->connectedMin = option("-connected", lab->connectedMin, 0, 100);
    lab->featureMax = option("-features", lab->featureMax, 0, 100);
    lab->variation = option("-variation", lab->variation, 0, 128);
    lab->contrast = option("-contrast", lab->contrast, 0, 32);
    for (int j = 0; j < lab->roomCount; j++)
    {
        room_t *r = &lab->rooms[j];
        r->occupied = WFC_Depth(r, players[consoleplayer].mo) > 0;
        r->nonce = option("-wfcseed", 0, 0, UINT32_MAX);
        r->selection = option("-theme", -1, -1, PROFILES - 1);
    }
}

// Keep the first trip visually distinct even when the player looks back
// from another chamber. Explicit theme and retain settings still win.
static int nextProfile(const room_t *r)
{
    if (r->selection >= 0)
        return r->selection;
    if (lab->retain)
        return r->profile;
    int next = (r->profile + 1) % PROFILES;
    if (lab->roomCount == 2)
        return next;
    boolean used[PROFILES] = {false};
    for (int i = 0; i < lab->roomCount; i++)
    {
        const room_t *other = &lab->rooms[i];
        used[other->profile] = true;
        if (other != r && (other->valid || other->phase == RELEASED || other->phase == SOLVING ||
                           other->phase == VALIDATING))
            used[other->nextProfile] = true;
    }
    for (int i = 0; i < PROFILES; i++)
        if (!used[(next + i) % PROFILES])
            return (next + i) % PROFILES;
    // Six rooms can occupy every theme. Skip the next room in the circuit.
    return lab->paths ? (r->profile + 2) % PROFILES : next;
}

static void release(room_t *r)
{
    if (r->valid)
    {
        r->phase = RECONSTRUCTING;
        return;
    }
    for (int i = 0; i < lab->count; i++)
        r->cells[i].original = r->cells[i].current;
    r->phase = RELEASED;
    r->targetSeed = r->seed * 1664525u + 1013904223u + r->index + r->nonce++;
    r->nextProfile = nextProfile(r);
}

static void occupancy(room_t *r)
{
    mobj_t *mo = players[consoleplayer].mo;
    int id = lab->owner[mo->subsector->sector - sectors] - 1;
    fixed_t depth = WFC_Depth(r, mo);
    // Require path membership as well as crossing the eight-unit deadband.
    // The same room may now have doors on three different sides.
    boolean inPath = lab->paths ? id >= lab->mutableCount : id == lab->mutableCount + r->index;
    if (r->occupied && inPath && depth <= -8 * FRACUNIT)
    {
        r->occupied = false;
        lab->selected = r->index;
        if (r->phase == STABLE || r->phase == RESTORING)
            release(r);
    }
    else if (!r->occupied && id / lab->count == r->index && depth >= 8 * FRACUNIT)
    {
        r->occupied = true;
        r->replay = false;
        if (r->phase == RECONSTRUCTING)
            r->phase = RESTORING;
        else if (r->phase == RELEASED || r->phase == SOLVING || r->phase == VALIDATING)
        {
            r->phase = STABLE;
            r->valid = false;
        }
    }
}

static void advance(room_t *r, int direction)
{
    int next = r->position + lab->speed * (direction > 0 ? lab->down : -lab->up);
    if (next > lab->end)
        next = lab->end;
    if (next < 0)
        next = 0;
    if (!WFC_Animate(r, (double)next / lab->end))
        return;
    r->position = next;
    if (next == 0)
    {
        r->paused = false;
        r->phase = r->replay ? RECONSTRUCTING : STABLE;
        r->valid = r->replay || !lab->discard;
        r->replay = false;
    }
    else if (next == lab->end)
    {
        for (int i = 0; i < lab->count; i++)
            r->cells[i].original = r->cells[i].current;
        r->seed = r->targetSeed;
        r->profile = r->nextProfile;
        r->paused = false;
        r->phase = COMMITTED;
        r->valid = false;
        r->replay = false;
    }
}

void WFC_Tick(void)
{
    if (!lab)
        return;
    for (int j = 0; j < lab->roomCount; j++)
    {
        room_t *r = &lab->rooms[j];
        if (r->phase == COMMITTED)
        {
            r->position = 0;
            r->progress = 0;
            r->phase = STABLE;
            for (int i = 0; i < lab->count; i++)
                r->cells[i].progress = 0;
        }
        boolean wasInside = r->occupied;
        occupancy(r);
        if (lab->trace && wasInside != r->occupied)
            fprintf(stderr, "WFC %c %s tick %d seed %u\n", 'A' + j, r->occupied ? "enter" : "leave",
                    leveltime, r->targetSeed);
        if (r->step && r->valid)
        {
            advance(r, r->step);
            r->step = 0;
            continue;
        }
        if (r->paused)
            continue;
        switch (r->phase)
        {
        case RELEASED:
            WFC_Begin(r);
            break;
        case SOLVING:
        case VALIDATING:
            WFC_Solve(r);
            break;
        case RECONSTRUCTING:
            advance(r, 1);
            break;
        case RESTORING:
            advance(r, -1);
            break;
        default:
            break;
        }
    }
    // Sample both ends after all room clocks have advanced.
    if (lab->paths)
        WFC_MovePaths();
}

// Leave menu function keys, automap and screen-size shortcuts alone.
// Input only requests state changes. Physical writes stay on the ticker.
int WFC_Key(int key)
{
    if (!lab)
        return 0;
    room_t *r = lab->rooms + lab->selected;
    switch (key)
    {
    case 'u':
        lab->selected = (lab->selected + 1) % lab->roomCount;
        break;
    case 'i':
        r->selection = (r->selection + 2) % (PROFILES + 1) - 1;
        break;
    case 'g':
    case 'o':
        if (r->position == 0 && r->phase == STABLE)
        {
            r->valid = false;
            if (key == 'o')
                r->nonce += 0x9e3779b9u;
            release(r);
            r->paused = false;
        }
        break;
    case 'h':
        r->step = 0;
        r->replay = false;
        if (r->valid)
            r->phase = RECONSTRUCTING;
        r->paused = false;
        break;
    case 'j':
        if (r->valid)
            r->phase = r->phase == RECONSTRUCTING ? RESTORING : RECONSTRUCTING;
        r->replay = false;
        break;
    case 'k':
        r->paused = !r->paused;
        break;
    case '[':
    case ']':
        if (r->valid)
        {
            r->step = key == ']' ? 1 : -1;
            r->paused = true;
            r->phase = r->step > 0 ? RECONSTRUCTING : RESTORING;
        }
        break;
    case 'z':
        if (lab->speed > 1)
            lab->speed /= 2;
        break;
    case 'x':
        if (lab->speed < 16)
            lab->speed *= 2;
        break;
    case 'p':
    case 'y':
        r->step = 0;
        if (r->valid)
        {
            r->phase = RESTORING;
            r->paused = false;
            r->replay = key == 'y';
        }
        else if (r->phase != COMMITTED)
        {
            r->phase = STABLE;
            r->paused = false;
        }
        break;
    case 'b':
        for (int j = 0; j < lab->roomCount; j++)
            if (lab->rooms[j].position)
                return 1;
        lab->euclidean = !lab->euclidean;
        break;
    case 'l':
        lab->dark = !lab->dark;
        break;
    case 'v':
        lab->diagnostics = !lab->diagnostics;
        break;
    case 'n':
        lab->diagnostics = true;
        lab->view = (lab->view + 1) % 11;
        break;
    default:
        return 0;
    }
    return 1;
}
