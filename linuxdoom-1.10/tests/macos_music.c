// No WAD or audio hardware needed. Render an isolated test tone into memory.
#include "i_sound.h"
#include "m_argv.h"
#include "mus.h"

#include <assert.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static const byte tone[] = {
    'M','U','S',26, 7,0, 16,0, 1,0, 0,0, 0,0, 0,0,
    0x90, 60 | 128, 100, 35, 0, 60, 0x60
};

static void CheckDecoder(void)
{
    const byte data[] = {
        'M','U','S',26, 22,0, 16,0, 2,0, 0,0, 0,0, 0,0,
        0x40,0,10, 0x41,3,96, 0x2f,129, 0x30,11,
        0x11,128 | 60,70, 0x1f,128 | 40,88, 0x91,60,0x81,5,
        0x60,0
    };
    mus_event_t *events;
    assert(MUS_Decode(data, sizeof(data), &events) == 7);
    assert(events[0].status == 0xc0 && events[0].data1 == 10);
    assert(events[1].status == 0xb1 && events[1].data1 == 7 && events[1].data2 == 96);
    assert(events[2].status == 0xe9 && events[2].data1 == 64 && events[2].data2 == 64);
    assert(events[3].status == 0xb0 && events[3].data1 == 123);
    assert(events[5].status == 0x99 && events[5].data2 == 88);
    assert(events[6].status == 0x91 && events[6].data2 == 70 && events[6].ticks == 133);
    free(events);

    byte bad[sizeof(data)];
    for (size_t i = 0; i < sizeof(data) - 2; ++i)
    {
        memcpy(bad, data, sizeof(data));
        if (i >= 16)
            bad[4] = i - 16;
        assert(!MUS_Decode(bad, i, &events) && !events);
    }
    memcpy(bad, data, sizeof(data));
    bad[17] = 10; // Invalid controller
    assert(!MUS_Decode(bad, sizeof(bad), &events));
    memcpy(bad, data, sizeof(data));
    memset(bad + 16, 0xff, 8);
    bad[16] = 0xd0; // Overflowing delay
    assert(!MUS_Decode(bad, sizeof(bad), &events));
    memcpy(bad, tone, sizeof(tone));
    bad[19] = 0; // No time would elapse when looping
    assert(!MUS_Decode(bad, sizeof(tone), &events));
    bad[6] = 255;
    assert(!MUS_Decode(bad, sizeof(tone), &events));
}

static float Render(unsigned frames)
{
    float output[MUSIC_RATE / 2 * 2] = {0};
    assert(frames <= MUSIC_RATE / 2);
    I_MixMusic(output, frames);
    float peak = 0;
    for (unsigned i = 0; i < frames * 2; ++i)
    {
        assert(isfinite(output[i]));
        peak = fmaxf(peak, fabsf(output[i]));
    }
    return peak;
}

int main(void)
{
    CheckDecoder();
    I_InitMusic();
    assert(I_MusicEnabled());
    I_SetMusicVolume(15);
    int song = I_RegisterSong(tone, sizeof(tone));
    assert(song);
    I_PlaySong(song, 0);
    I_PauseSong(song);
    assert(Render(MUSIC_RATE / 2) == 0 && I_QrySongPlaying(song));
    I_ResumeSong(song);
    assert(Render(MUSIC_RATE / 4 - 1) > 0 && I_QrySongPlaying(song));
    Render(1);
    assert(!I_QrySongPlaying(song));

    int loop = I_RegisterSong(tone, sizeof(tone));
    I_PlaySong(loop, 1);
    I_StopSong(song); // A stale handle must not stop the replacement.
    I_SetMusicVolume(0);
    assert(Render(MUSIC_RATE / 2) == 0 && I_QrySongPlaying(loop));
    I_SetMusicVolume(8);
    assert(Render(MUSIC_RATE / 2) > 0 && I_QrySongPlaying(loop));
    I_UnRegisterSong(loop);
    assert(!I_QrySongPlaying(loop) && Render(256) == 0);
    I_ShutdownMusic();

    char *args[] = {"doom", "-nomusic"};
    myargc = 2;
    myargv = args;
    I_InitMusic();
    assert(!I_MusicEnabled() && !I_RegisterSong(tone, sizeof(tone)));
    I_ShutdownMusic();
    puts("Mac music tests passed");
    return 0;
}
