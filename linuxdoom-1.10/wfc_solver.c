#include "wfc_internal.h"
#include <time.h>

static unsigned draw(solver_t *v)
{
    v->rng = v->rng * 1664525u + 1013904223u;
    return v->rng >> 8;
}

// Dirty-set propagation. Each enqueue either initializes a cell or removes
// at least one bit. Duplicates are coalesced, so the stack fits CAP.
static boolean propagate(room_t *r, int first)
{
    int stack[CAP], top = 0;
    boolean pending[CAP] = {0};
    for (int i = 0; i < lab->count; i++)
        if (first < 0 || first == i)
        {
            stack[top++] = i;
            pending[i] = true;
        }
    while (top)
    {
        int i = stack[--top];
        pending[i] = false;
        cell_t *c = &r->cells[i];
        if (!c->mask)
            return false;
        for (int k = 0; k < c->degree; k++)
        {
            int j = c->neighbor[k];
            cell_t *d = &r->cells[j];
            unsigned m = d->mask & lab->support[c->mask];
            if (!m)
                return false;
            if (d->mask == m)
                continue;
            d->mask = m;
            if (!pending[j])
            {
                pending[j] = true;
                stack[top++] = j;
            }
        }
    }
    return true;
}

static boolean attempt(room_t *r)
{
    solver_t *v = &r->solver;
    theme_t *t = &lab->themes[r->nextProfile];
    v->rng = r->targetSeed + 0x9e3779b9u * v->attempts++;
    for (int i = 0; i < lab->count; i++)
    {
        cell_t *c = &r->cells[i];
        c->mask = 0;
        c->entropy = 0;
        for (int k = 0; k < ROLES; k++)
        {
            architecture_t s = WFC_State(t, k);
            // Dense partitions can strand an open sliver behind closed cells.
            // After four failed layouts keep height and material changes, but
            // remove blocking roles. The same clearance tests still apply.
            if (lab->roomCount == 4 && v->attempts > 4 && s.floor == s.ceiling)
                continue;
            if (c->lane && k != OPEN)
                continue;
            if (s.floor != s.ceiling &&
                (abs(s.floor) > lab->variation * FRACUNIT ||
                 abs(s.ceiling - 128 * FRACUNIT) > lab->variation * FRACUNIT))
                continue;
            c->mask |= 1u << k;
        }
    }
    return propagate(r, -1);
}

void WFC_Begin(room_t *r)
{
    r->solver = (solver_t){0};
    r->valid = false;
    r->phase = SOLVING;
    if (!attempt(r))
        r->solver.failure = "initial contradiction";
}

static int collapse(room_t *r)
{
    theme_t *t = &lab->themes[r->nextProfile];
    int weights[ROLES] = {22, (t->mass + 1) / 2, 3, 9, 4, 7, 5, 6, 9, 4};
    int best = -1, total = 0, chosen[ROLES] = {0};
    double minimum = INFINITY;
    for (int i = 0; i < lab->count; i++)
    {
        cell_t *c = &r->cells[i];
        if (!c->mask)
            return -1;
        c->entropy = 0;
        if (!(c->mask & (c->mask - 1)))
            continue;
        int sum = 0, w[ROLES];
        double weighted = 0;
        memcpy(w, weights, sizeof(w));
        for (int j = 0; j < c->degree; j++)
        {
            unsigned mask = r->cells[c->neighbor[j]].mask;
            if (mask && !(mask & (mask - 1)))
            {
                int role = __builtin_ctz(mask);
                // Positive spatial correlation without letting the protected lane
                // force the entire room open.
                w[role] += role == OPEN ? 5 : role == SOLID ? 17 : 26;
            }
        }
        for (int j = 0; j < ROLES; j++)
            if (c->mask & (1u << j))
            {
                sum += w[j];
                weighted += w[j] * log(w[j]);
            }
        c->entropy = log(sum) - weighted / sum;
        double score = c->entropy + draw(&r->solver) * 1e-16;
        if (score < minimum)
        {
            minimum = score;
            best = i;
            total = sum;
            memcpy(chosen, w, sizeof(w));
        }
    }
    if (best < 0)
        return 0;
    cell_t *c = &r->cells[best];
    int pick = draw(&r->solver) % total;
    for (int j = 0; j < ROLES; j++)
        if (c->mask & (1u << j))
        {
            pick -= chosen[j];
            if (pick < 0)
            {
                c->mask = 1u << j;
                if (lab->trace)
                    fprintf(stderr, "WFC %c seed %u try %d cell %d H %.3f role %d\n",
                            'A' + r->index, r->targetSeed, r->solver.attempts, best, c->entropy, j);
                break;
            }
        }
    r->solver.decisions++;
    return propagate(r, best) ? 1 : -1;
}

void WFC_Solve(room_t *r)
{
    solver_t *v = &r->solver;
    clock_t start = clock();
    if (r->phase == VALIDATING)
    {
        v->failure = WFC_Validate(r);
        if (!v->failure)
        {
            r->valid = true;
            r->phase = RECONSTRUCTING;
        }
    }
    else
    {
        for (int i = 0; i < lab->budget && !v->failure; i++)
        {
            int status = collapse(r);
            if (status > 0)
                continue;
            if (status < 0)
            {
                v->failure = "empty domain";
                break;
            }
            for (int j = 0; j < lab->count; j++)
            {
                cell_t *c = &r->cells[j];
                c->target = WFC_State(&lab->themes[r->nextProfile], __builtin_ctz(c->mask));
            }
            r->phase = VALIDATING;
            break;
        }
    }
    if (v->failure)
    {
        v->contradictions++;
        if (lab->trace || v->attempts >= lab->retries)
            fprintf(stderr, "WFC %c seed %u attempt %d: %s\n", 'A' + r->index, r->targetSeed,
                    v->attempts, v->failure);
        if (v->attempts >= lab->retries)
            r->phase = STABLE;
        else
        {
            v->failure = attempt(r) ? NULL : "initial contradiction";
            r->phase = SOLVING;
        }
    }
    v->ms += 1000. * (clock() - start) / CLOCKS_PER_SEC;
}
