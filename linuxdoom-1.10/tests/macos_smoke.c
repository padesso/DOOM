// Exercise the Mac backend with a tiny synthetic IWAD in an isolated directory.
#include "doomdef.h"
#include "doomstat.h"
#include "d_main.h"
#include "hu_stuff.h"
#include "i_sound.h"
#include "i_system.h"
#include "i_video.h"
#include "m_argv.h"
#include "m_misc.h"
#include "m_random.h"
#include "p_local.h"
#include "p_saveg.h"
#include "s_sound.h"
#include "v_video.h"
#include "r_draw.h"
#include "w_wad.h"
#include "z_zone.h"

#include <SDL.h>
#include <assert.h>

extern char *chat_macros[];
extern short mixbuffer[];

static void WriteFixture(void)
{
    // A single 1x1 patch with pixel index 42 and a texture referencing it.
    static const byte patch[] = {1,0,1,0, 0,0,0,0, 12,0,0,0, 0,1,0,42,0,255};
    static const byte names[] = {1,0,0,0, 'T','E','S','T',0,0,0,0};
    // A 42-byte two-patch record puts WALL on a two-byte boundary.
    static const byte texture[86] = {
        2,0,0,0, 12,0,0,0, 54,0,0,0,
        [12] = 'P','A','I','R', [24] = 2,0,1,0, [32] = 2,
        [44] = 1,
        [54] = 'W','A','L','L', [66] = 1,0,1,0, [74] = 1
    };
    static const byte palette[768] = {[42 * 3] = 255};
    static const byte sound[9] = {3,0,17,43,1,0,0,0,200};
    static const byte bank[8 + 175 * 36] = "#OPL_II#";
    // One tick of silence to exercise the game's song selection and lifetime.
    static const byte score[] = {'M','U','S',26, 3,0, 16,0, 0,0,0,0,0,0,0,0, 0xd0,1,0x60};
    static const struct { char name[8]; const byte *data; int size; } lumps[] = {
        {"PNAMES", names, sizeof(names)}, {"TEST", patch, sizeof(patch)},
        {"TEXTURE1", texture, sizeof(texture)}, {"PLAYPAL", palette, sizeof(palette)},
        {"COLORMAP", palette, 256}, {"DSPISTOL", sound, sizeof(sound)},
        {"GENMIDI", bank, sizeof(bank)}, {"D_INTROA", score, sizeof(score)},
        {"D_INTRO", score, sizeof(score)}, {"D_E1M1", score, sizeof(score)},
        {"S_START"}, {"S_END"}, {"F_START"}, {"F_END"}
    };
    enum { count = sizeof(lumps) / sizeof(*lumps) };
    wadinfo_t header = {"IWAD", count, sizeof(header)};
    filelump_t entries[count];
    // Never replace a game file if the test is run outside make's temporary directory.
    FILE *file = fopen("doomu.wad", "wbx");
    assert(file);
    fseek(file, sizeof(header) + sizeof(entries), SEEK_SET);
    for (int i = 0; i < count; ++i)
    {
        memcpy(entries[i].name, lumps[i].name, 8);
        entries[i].filepos = ftell(file);
        entries[i].size = lumps[i].size;
        if (lumps[i].size)
            fwrite(lumps[i].data, 1, lumps[i].size, file);
    }
    rewind(file);
    fwrite(&header, sizeof(header), 1, file);
    fwrite(entries, sizeof(entries), 1, file);
    assert(!ferror(file));
    fclose(file);
}

static void CheckSaveRoundTrip(void)
{
    savewriter_t save = {0};
    sector_t sector = {.floorheight = 12 * FRACUNIT, .tag = 9};
    line_t line = {.sidenum = {0, -1}, .flags = 3};
    side_t side = {.midtexture = 7};
    numsectors = numlines = numsides = 1;
    sectors = &sector;
    lines = &line;
    sides = &side;
    playeringame[0] = true;
    players[0].psprites[0].state = &states[2];
    *P_ReserveSave(&save, 1) = 42;
    P_ArchivePlayers(&save);
    P_ArchiveWorld(&save);

    players[0].psprites[0].state = NULL;
    sector.floorheight = line.flags = side.midtexture = 0;
    save_p = save.data + 1;
    P_UnArchivePlayers();
    P_UnArchiveWorld();
    assert(save_p == save.data + save.length && save.data[0] == 42);
    assert(players[0].psprites[0].state == &states[2]);
    assert(sector.floorheight == 12 * FRACUNIT && sector.tag == 9);
    assert(line.flags == 3 && side.midtexture == 7);

    free(save.data);
    save_p = NULL;
    playeringame[0] = false;
    numsectors = numlines = numsides = 0;
    sectors = NULL;
    lines = NULL;
    sides = NULL;
}

static void CheckLargeSave(void)
{
    // Exceed both the old screen allocation and the original save limit.
    enum { count = 2048 };
    mobj_t *objects = calloc(count, sizeof(*objects));
    assert(objects);
    P_InitThinkers();
    for (int i = 0; i < count; ++i)
    {
        objects[i].thinker.function.acp1 = (actionf_p1)P_MobjThinker;
        objects[i].state = &states[1];
        objects[i].health = i;
        P_AddThinker(&objects[i].thinker);
    }
    savewriter_t save = {0};
    P_ArchiveThinkers(&save);
    size_t stride = sizeof(void *) + sizeof(mobj_t);
    assert(save.length == count * stride + 1 && save.length > 0x2c000);
    assert(save.data[save.length - 1] == 0);
    for (int i = 0; i < count; ++i)
    {
        byte *entry = save.data + i * stride;
        mobj_t *record = (mobj_t *)(entry + sizeof(void *));
        assert(entry[0] == 1 && record->health == i && (uintptr_t)record->state == 1);
    }
    P_InitThinkers();
    free(objects);
    free(save.data);
}

static void CheckMusic(void)
{
    float output[1024] = {0};
    S_StartMusic(mus_intro);
    assert(I_QrySongPlaying(S_music[mus_introa].handle));
    S_PauseSound();
    I_MixMusic(output, 512);
    assert(I_QrySongPlaying(S_music[mus_introa].handle));
    S_ResumeSound();
    I_MixMusic(output, 512);
    S_UpdateSounds(NULL);
    assert(!S_music[mus_introa].data);

    S_ChangeMusic(mus_e1m1, true);
    I_MixMusic(output, 512);
    assert(I_QrySongPlaying(S_music[mus_e1m1].handle));
    S_ChangeMusic(mus_intro, false);
    assert(!S_music[mus_e1m1].data && S_music[mus_introa].data);
    S_StopMusic();
    assert(!S_music[mus_introa].data);
    // Simulate the earlier FM lump belonging to a different WAD.
    int fm = W_GetNumForName("D_INTROA");
    int source = lumpinfo[fm].handle;
    lumpinfo[fm].handle = -1;
    S_StartMusic(mus_intro);
    assert(S_music[mus_intro].data && !S_music[mus_introa].data);
    S_StopMusic();
    lumpinfo[fm].handle = source;
    I_CycleMusicMode();
    I_CycleMusicMode();
    S_StartMusic(mus_intro);
    assert(S_music[mus_intro].data && !S_music[mus_introa].data);
    S_StopMusic();
    I_CycleMusicMode();
}

static void CheckMusicKey(void)
{
    extern int key_use, key_music, showMessages;
    extern patch_t *hu_font[HU_FONTSIZE];
    for (int i = 0; i < HU_FONTSIZE; ++i)
        hu_font[i] = W_CacheLumpName("TEST", PU_STATIC);
    gameepisode = gamemap = 1;
    HU_Start();
    showMessages = 0;
    eventtail = eventhead; // Prior checks inspected the pending events directly.
    SDL_Event key = {.type = SDL_KEYDOWN};
    key.key.keysym.scancode = SDL_SCANCODE_GRAVE;
    // The layout character would normally trigger a screen-size change.
    key.key.keysym.sym = SDLK_MINUS;
    gamestate = GS_LEVEL;
    S_ChangeMusic(mus_e1m1, true);
    int song = S_music[mus_e1m1].handle;
    assert(I_MusicMode() == SB16_CLASSIC);
    assert(SDL_PushEvent(&key) == 1);
    I_StartTic();
    D_ProcessEvents();
    assert(I_MusicMode() == SB16_ENHANCED);
    screens[0][0] = 0;
    HU_Drawer();
    assert(screens[0][0] == 42);
    showMessages = 1;
    players[consoleplayer].message = "PICKUP";
    HU_Ticker();
    assert(!players[consoleplayer].message);
    automapactive = true;
    assert(SDL_PushEvent(&key) == 1);
    I_StartTic();
    D_ProcessEvents();
    assert(I_MusicMode() == SB16_ENHANCED); // Automap took zoom-out.
    automapactive = false;
    key.key.repeat = 1;
    assert(SDL_PushEvent(&key) == 1);
    I_StartTic();
    D_ProcessEvents();
    key.key.repeat = 0;

    SDL_Event opener = {.type = SDL_KEYDOWN};
    opener.key.keysym.sym = SDLK_ESCAPE;
    assert(SDL_PushEvent(&opener) == 1);
    assert(SDL_PushEvent(&key) == 1);
    I_StartTic();
    D_ProcessEvents();
    assert(menuactive && I_MusicMode() == SB16_ENHANCED);
    menuactive = false;
    netgame = true;
    key.key.keysym.sym = SDLK_HASH;
    key_music = opener.key.keysym.sym = SDLK_t;
    assert(SDL_PushEvent(&opener) == 1);
    assert(SDL_PushEvent(&key) == 1);
    I_StartTic();
    D_ProcessEvents();
    assert(chat_on && I_MusicMode() == SB16_ENHANCED);
    assert(HU_dequeueChatChar() && HU_dequeueChatChar() == '#');
    netgame = chat_on = false;

    key_music = 0;
    extern boolean gamekeydown[];
    int saved = key_use;
    key_use = key.key.keysym.sym = SDLK_BACKQUOTE;
    assert(SDL_PushEvent(&key) == 1);
    I_StartTic();
    D_ProcessEvents();
    assert(gamekeydown[key_use] && I_MusicMode() == SB16_ENHANCED);
    key.type = SDL_KEYUP;
    assert(SDL_PushEvent(&key) == 1);
    I_StartTic();
    D_ProcessEvents();
    assert(!gamekeydown[key_use]);
    key_use = saved;

    key.type = SDL_KEYDOWN;
    key_music = key.key.keysym.sym = SDLK_BACKSLASH;
    key.key.keysym.scancode = SDL_SCANCODE_BACKSLASH;
    assert(SDL_PushEvent(&key) == 1);
    I_StartTic();
    D_ProcessEvents();
    assert(I_MusicMode() == MAC_MIDI);
    key_music = key.key.keysym.sym = SDLK_9;
    key.key.keysym.scancode = SDL_SCANCODE_9;
    assert(SDL_PushEvent(&key) == 1);
    I_StartTic();
    D_ProcessEvents();
    assert(I_MusicMode() == SB16_CLASSIC && I_QrySongPlaying(song));
    key_music = 0;
    S_StopMusic();
}

static void CheckPositionalSound(void)
{
    mobj_t listener = {0};
    mobj_t source = {.x = FRACUNIT};
    players[consoleplayer].mo = &listener;
    // The third random value produces a pitch below normal, so the first
    // nonzero sample plays twice even after the source moves.
    M_ClearRandom();
    M_Random();
    M_Random();
    S_StartSound(&source, sfx_shotgn);
    source.y = 32 * FRACUNIT;
    S_UpdateSounds(&listener);
    I_UpdateSound();
    assert(mixbuffer[0] != mixbuffer[1]);
    assert(mixbuffer[0] == mixbuffer[2] && mixbuffer[1] == mixbuffer[3]);
    S_StopSound(&source);
    players[consoleplayer].mo = NULL;
}

int main(int argc, char **argv)
{
    myargc = argc;
    myargv = argv;
    assert(M_CheckParm("-config"));
    M_LoadDefaults();
    assert(mouseSensitivity == 7 && !strcmp(chat_macros[0], "Mac test"));
    assert(!strcmp(chat_macros[1], "space "));
    M_SaveDefaults();

    WriteFixture();
    IdentifyVersion();
    assert(gamemode == retail && wadfiles[0] && !wadfiles[1]);
    V_Init();
    Z_Init();
    W_InitMultipleFiles(wadfiles);
    R_InitData();
    R_InitTranslationTables();
    assert(!((uintptr_t)colormaps & 255) && !((uintptr_t)translationtables & 255));
    assert(R_GetColumn(R_TextureNumForName("WALL"), 0)[0] == 42);
    assert(R_GetColumn(R_TextureNumForName("PAIR"), 1)[0] == 42);
    CheckSaveRoundTrip();
    CheckLargeSave();

    I_InitSound();
    S_Init(15, 0);
    CheckMusic();
    CheckPositionalSound();
    int handle = I_StartSound(sfx_chgun, 15, 128, 128, 0);
    assert(I_SoundIsPlaying(handle));
    I_StopSound(handle);
    assert(!I_SoundIsPlaying(handle));
    assert(I_GetSfxLumpNum(&S_sfx[sfx_chgun]) == W_GetNumForName("DSPISTOL"));
    assert(I_GetSfxLumpNum(&S_sfx[sfx_shotgn]) == W_GetNumForName("DSPISTOL"));
    handle = I_StartSound(sfx_chgun, 15, 128, 128, 0);
    I_UpdateSound();
    assert(!I_SoundIsPlaying(handle));
    assert(mixbuffer[0] > 12000 && mixbuffer[1] > 12000);
    handle = I_StartSound(sfx_shotgn, 0, 128, 128, 0);
    I_UpdateSoundParams(handle, 15, 0, 64);
    I_UpdateSound();
    assert(mixbuffer[0] > 18000 && mixbuffer[1] == 0);
    assert(I_SoundIsPlaying(handle));
    I_UpdateSound();
    assert(!I_SoundIsPlaying(handle));
    handle = I_StartSound(sfx_chgun, 15, 128, 64, 0);
    I_WaitVBL(1);
    assert(!I_SoundIsPlaying(handle));

    I_InitGraphics();
    screens[0][0] = 42;
    I_FinishUpdate();
    SDL_Event key = {.type = SDL_KEYDOWN};
    key.key.keysym.sym = SDLK_UP;
    assert(SDL_PushEvent(&key) == 1);
    I_StartTic();
    assert(eventhead == 1 && events[0].type == ev_keydown && events[0].data1 == KEY_UPARROW);
    key.key.repeat = 1;
    assert(SDL_PushEvent(&key) == 1);
    I_StartTic();
    assert(eventhead == 1);
    menuactive = true;
    assert(SDL_PushEvent(&key) == 1);
    SDL_Event click = {.type = SDL_MOUSEBUTTONDOWN};
    click.button.button = SDL_BUTTON_LEFT;
    assert(SDL_PushEvent(&click) == 1);
    click.type = SDL_MOUSEBUTTONUP;
    assert(SDL_PushEvent(&click) == 1);
    I_StartTic();
    assert(events[1].type == ev_keydown && events[1].data1 == KEY_UPARROW);
    if (M_CheckParm("-nomouse"))
        assert(eventhead == 2);
    else
    {
        assert(eventhead == 4);
        assert(events[2].type == ev_mouse && events[2].data1 == 1);
        assert(events[3].type == ev_mouse && events[3].data1 == 0);
    }
    menuactive = false;
    chat_on = true;
    int before = eventhead;
    key.key.keysym.sym = SDLK_BACKSPACE;
    assert(SDL_PushEvent(&key) == 1);
    I_StartTic();
    assert(eventhead == before + 1 && events[before].data1 == KEY_BACKSPACE);
    chat_on = false;
    CheckMusicKey();
    Z_CheckHeap();
    I_ShutdownMusic();
    I_ShutdownSound();
    I_ShutdownGraphics();
    puts("\nMac smoke test passed");
    return 0;
}
