// Exercise the Mac backend with a tiny synthetic IWAD in an isolated directory.
#include "doomdef.h"
#include "doomstat.h"
#include "d_main.h"
#include "i_sound.h"
#include "i_system.h"
#include "i_video.h"
#include "m_argv.h"
#include "m_misc.h"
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
    static const byte texture[40] = {
        1,0,0,0, 8,0,0,0, 'W','A','L','L',0,0,0,0,
        0,0,0,0, 1,0,1,0, 0,0,0,0, 1,0
    };
    static const byte palette[768] = {[42 * 3] = 255};
    static const byte sound[9] = {3,0,17,43,1,0,0,0,200};
    static const struct { char name[8]; const byte *data; int size; } lumps[] = {
        {"PNAMES", names, sizeof(names)}, {"TEST", patch, sizeof(patch)},
        {"TEXTURE1", texture, sizeof(texture)}, {"PLAYPAL", palette, sizeof(palette)},
        {"COLORMAP", palette, 256}, {"DSPISTOL", sound, sizeof(sound)},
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

int main(int argc, char **argv)
{
    myargc = argc;
    myargv = argv;
    assert(M_CheckParm("-config"));
    M_LoadDefaults();
    assert(mouseSensitivity == 7 && !strcmp(chat_macros[0], "Mac test"));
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

    I_InitSound();
    I_SetChannels();
    int handle = I_StartSound(sfx_chgun, 64, 128, 128, 0);
    assert(I_SoundIsPlaying(handle));
    I_StopSound(handle);
    assert(!I_SoundIsPlaying(handle));
    assert(I_GetSfxLumpNum(&S_sfx[sfx_chgun]) == W_GetNumForName("DSPISTOL"));
    handle = I_StartSound(sfx_chgun, 64, 128, 128, 0);
    I_SubmitSound();
    assert(!I_SoundIsPlaying(handle));
    assert(mixbuffer[0] > 0 && mixbuffer[1] > 0);

    I_InitGraphics();
    screens[0][0] = 42;
    I_FinishUpdate();
    SDL_Event key = {.type = SDL_KEYDOWN};
    key.key.keysym.sym = SDLK_UP;
    assert(SDL_PushEvent(&key) == 1);
    I_StartTic();
    assert(eventhead == 1 && events[0].type == ev_keydown && events[0].data1 == KEY_UPARROW);
    Z_CheckHeap();
    I_ShutdownSound();
    I_ShutdownGraphics();
    puts("\nMac smoke test passed");
    return 0;
}
