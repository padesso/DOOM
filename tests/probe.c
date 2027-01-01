// Standalone main linked with the unmodified Mac game objects.
// Read commands from stdin. T resets a route, M walks it, V samples a view.
#include <stdio.h>
#include <string.h>
#include <stdlib.h>
#include <time.h>
#include "doomdef.h"
#include "doomstat.h"
#include "d_main.h"
#include "g_game.h"
#include "hu_stuff.h"
#include "i_system.h"
#include "m_argv.h"
#include "m_menu.h"
#include "m_misc.h"
#include "p_setup.h"
#include "p_tick.h"
#include "p_local.h"
#include "r_local.h"
#include "s_sound.h"
#include "st_stuff.h"
#include "v_video.h"
#include "w_wad.h"
#include "wfc.h"
#include "z_zone.h"

extern void D_CheckNetGame(void);
extern void R_ExecuteSetViewSize(void);
extern visplane_t visplanes[], *lastvisplane;
extern short openings[];
static int frames, planes, draws, slots;
static clock_t elapsed;

static int render(player_t *player, int label)
{
    player->viewz = player->mo->z + VIEWHEIGHT;
    for (unsigned i = 0; i < 8; i++) {
        player->mo->angle = i * ANG45;
        clock_t start = clock();
        R_RenderPlayerView(player);
        elapsed += clock() - start;
        frames++;
        if (lastvisplane - visplanes > planes) planes = lastvisplane - visplanes;
        if (ds_p - drawsegs > draws) draws = ds_p - drawsegs;
        if (lastopening - openings > slots) slots = lastopening - openings;
        if (planes >= (WFC_Active() ? WFC_PLANES : 128) || draws >= MAXDRAWSEGS || slots >= SCREENWIDTH*64)
            return 1;
        if (i == 1 && label >= 0) {
            char path[64];
            snprintf(path, sizeof(path), "view-%d.raw", label);
            FILE *f = fopen(path, "wb");
            if (!f) return 1;
            if (fwrite(screens[0], 1, SCREENWIDTH*SCREENHEIGHT, f) != SCREENWIDTH*SCREENHEIGHT)
                return 1;
            fclose(f);
        }
    }
    return 0;
}

static void setup(int argc, char **argv)
{
    myargc = argc;
    myargv = argv;
    gamemode = retail;
    D_AddFile(argv[1]);
    if (strcmp(argv[2], "-")) D_AddFile(argv[2]);
    V_Init();
    M_LoadDefaults();
    Z_Init();
    W_InitMultipleFiles(wadfiles);
    M_Init();
    R_Init();
    P_Init();
    I_Init();
    D_CheckNetGame();
    S_Init(0,0);
    HU_Init();
    ST_Init();
    G_InitNew(sk_medium,1,1);
    R_SetViewSize(11, 0);
    R_ExecuteSetViewSize();
}
#ifdef ROOM_TEST
#include "rooms.c"
#else
int main(int argc, char **argv)
{
    if (argc < 3) return 2;
    setup(argc, argv);
    if (M_CheckParm("-reconstruct") && !WFC_Active()) return 9;
    player_t *player = &players[0];
    mobj_t *mo = player->mo;
    // Exercise actual acceleration, friction and floor motion from spawn
    // before switching to controlled samples along the route centerlines.
    fixed_t start_y = mo->y;
    player->cmd.forwardmove = 0x19;  // walking speed in g_game.c
    for (int i = 0; i < 35; ++i) P_Ticker();
    if (mo->y - start_y < 64 * FRACUNIT) {
        fprintf(stderr, "Player could not walk north from spawn\n");
        return 7;
    }
    player->cmd.forwardmove = 0;
    mo->momx = mo->momy = mo->momz = 0;
    int moves = 0;
    char op;
    int x, y, label;
    while (scanf(" %c %d %d %d", &op, &x, &y, &label) == 4) {
        fixed_t px = x * FRACUNIT, py = y * FRACUNIT;
        if (op == 'T') {
            P_UnsetThingPosition(mo);
            mo->x = px;
            mo->y = py;
            P_SetThingPosition(mo);
            mo->floorz = mo->subsector->sector->floorheight;
            mo->ceilingz = mo->subsector->sector->ceilingheight;
        } else if (op == 'M') {
            if (abs(px-mo->x)>8*FRACUNIT || abs(py-mo->y)>8*FRACUNIT ||
                !P_TryMove(mo,px,py)) {
                fprintf(stderr,"Blocked at %d %d\n",x,y);
                return 3;
            }
            moves++;
        } else if (op == 'V') {
            if (render(player,label)) return 4;
        } else if (op == 'X') {
            mo->angle = ANG90;
            P_UseLines(player);
            if (gameaction != ga_completed) return 5;
        } else return 6;
        mo->z = mo->floorz;
    }
    if ((gameaction != ga_completed && W_CheckNumForName("DLAB002") < 0) || !moves || !frames) return 8;
    printf("\nPROBE %d %d %d %d %d %.3f\n",moves,frames,planes,draws,slots,
           1000.0 * elapsed / CLOCKS_PER_SEC);
    return 0;
}
#endif
