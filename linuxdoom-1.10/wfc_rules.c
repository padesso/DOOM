#include "wfc_internal.h"

#define BIT(k) (1u << (k))
static boolean pairAllowed(int a, int b)
{
    if (a == PILLAR && (b == SOLID || b == PILLAR))
        return false;
    if (a == ELEVATED && b != ELEVATED && b != PLATFORM && b != SOLID)
        return false;
    if (a == CATHEDRAL && b != CATHEDRAL && b != TALL && b != SOLID)
        return false;
    if (a == LOW && (b == TALL || b == PLATFORM))
        return false;
    if ((a == RECESSED || a == LIQUID) && b == PLATFORM)
        return false;
    return true;
}

void WFC_Rules(void)
{
    lab->solidMax = 32;
    lab->openMin = 60;
    lab->connectedMin = 45;
    lab->featureMax = 85;
    lab->variation = 128;
    lab->contrast = 16;
    lab->retries = 12;
    lab->budget = 12;
    for (int a = 0; a < ROLES; a++)
        for (int b = 0; b < ROLES; b++)
            if (pairAllowed(a, b) && pairAllowed(b, a))
                lab->support[BIT(a)] |= BIT(b);
    for (unsigned m = 1; m < (1u << ROLES); m++)
        lab->support[m] = lab->support[m & (m - 1)] | lab->support[m & -m];
}

// Keep all walkable floors within one reversible 24-unit step, even
// mid-wave. Closed cells meet at 16 so a rising floor never becomes a lift.
architecture_t WFC_State(theme_t *t, role_t role)
{
    architecture_t s = {0, 128 * FRACUNIT, t->flat, t->lid, t->light, t->wall, role};
    switch (role)
    {
    case SOLID:
    case PILLAR:
        s.floor = s.ceiling = 16 * FRACUNIT;
        s.wall = t->accent;
        break;
    case PLATFORM:
    case ELEVATED:
        s.floor = (role == PLATFORM ? t->rise : 16) * FRACUNIT;
        s.flat = t->alt;
        s.light += lab->contrast;
        break;
    case RECESSED:
    case LIQUID:
        s.floor = -8 * FRACUNIT;
        s.flat = role == LIQUID ? t->liquid : t->alt;
        s.light -= lab->contrast;
        break;
    case LOW:
        s.ceiling = 80 * FRACUNIT;
        s.light -= lab->contrast;
        break;
    case TALL:
    case CATHEDRAL:
        s.ceiling = (role == TALL ? 192 : 256) * FRACUNIT;
        s.light += lab->contrast;
        break;
    default:
        break;
    }
    return s;
}
