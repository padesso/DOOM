// No WAD or audio hardware needed. Render an isolated test tone into memory.
#include "i_sound.h"
#include "m_argv.h"
#include "mus.h"
#include "music_opl.h"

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

static int Peak(const int16_t *samples, int count)
{
    int peak = 0;
    for (int i = 0; i < count; ++i)
        if (abs(samples[i]) > peak)
            peak = abs(samples[i]);
    return peak;
}

static void CheckPolyphony(void)
{
    // Fill the remaining slots with very quiet notes. The lower-priority
    // sine tone should be stolen on the 10th and 19th notes respectively.
    int16_t mono[4096], stereo[4096];
    FM_Reset();
    FM_Event(0x98, 60, 120);
    for (int i = 1; i <= 18; ++i)
    {
        FM_Event(0x90, i, 1);
        if (i == 8 || i == 9 || i == 17 || i == 18)
        {
            FM_Render(mono, stereo, 2048);
            assert((Peak(mono + 2048, 2048) > 500) == (i < 9));
            assert((Peak(stereo + 2048, 2048) > 500) == (i < 18));
        }
    }
}

static void CheckHeadroom(void)
{
    // Drive the chip above the 16-bit range before the host mixer.
    int16_t mono[8192], stereo[8192];
    FM_Reset();
    FM_Event(0xb0, 7, 127);
    for (int i = 0; i < 18; ++i)
        FM_Event(0x90, 12, 127);
    FM_Render(mono, stereo, 4096);
    int raw = Peak(stereo, 8192);
    assert(raw > 24576 && raw < 32767);

    // Stack the same loud test tone across all nine compatibility voices.
    byte loud[16 + 3 + 9 * 3 + 2] = {
        'M','U','S',26, sizeof(loud) - 16,0, 16,0, 1,0, 0,0, 0,0, 0,0,
        0x40, 3, 127
    };
    for (int i = 0; i < 9; ++i)
    {
        loud[19 + i*3] = i == 8 ? 0x90 : 0x10;
        loud[20 + i*3] = 128 | 12;
        loud[21 + i*3] = 127;
    }
    loud[sizeof(loud) - 2] = 35;
    loud[sizeof(loud) - 1] = 0x60;
    int song = I_RegisterSong(loud, sizeof(loud));
    assert(song);
    I_PlaySong(song, 0);
    float peak = Render(4096);
    assert(peak > 0.75f && peak < 0.875f);
    I_CycleMusicMode();
    peak = Render(4096);
    assert(peak > 0.75f && peak < 0.875f);
    I_CycleMusicMode();
    I_CycleMusicMode();
    I_UnRegisterSong(song);
}

static void CheckTuning(void)
{
    // A4 with the GENMIDI piano's half-rate carrier should sound at 440 Hz.
    // Compare the actual oscillator output in both mixes, after attack.
    int16_t mono[2 * 4410], stereo[2 * 4410];
    FM_Reset();
    FM_Event(0xc0, 2, 0);
    FM_Event(0x90, 69, 120);
    FM_Render(mono, stereo, 4410);
    FM_Render(mono, stereo, 4410);
    int classic = 0, enhanced = 0;
    for (int i = 2; i < 2 * 4410; i += 2)
    {
        classic += mono[i-2] <= 0 && mono[i] > 0;
        enhanced += stereo[i-2] <= 0 && stereo[i] > 0;
    }
    assert(abs(classic - 44) <= 1 && abs(enhanced - 44) <= 1);
}

static void CheckControllers(void)
{
    int16_t mono[4096], stereo[4096];
    FM_Reset();
    FM_Event(0x90, 60, 120);
    FM_Event(0xb0, 64, 127);
    FM_Event(0xb0, 123, 0);
    FM_Render(mono, stereo, 2048);
    assert(Peak(mono + 2048, 2048) > 500);
    FM_Event(0xb0, 64, 0);
    FM_Render(mono, stereo, 2048);
    assert(Peak(mono + 2048, 2048) < 10);

    // Patch 1 has an infinite release. Silence one tail and one active note.
    FM_Event(0xc0, 1, 0);
    FM_Event(0x90, 60, 120);
    FM_Event(0x90, 70, 120);
    FM_Render(mono, stereo, 2048);
    FM_Event(0x80, 60, 0);
    FM_Render(mono, stereo, 2048);
    assert(Peak(mono + 2048, 2048) > 500);
    FM_Event(0xb0, 120, 0);
    FM_Render(mono, stereo, 2048);
    assert(Peak(mono + 2048, 2048) < 10 && Peak(stereo + 2048, 2048) < 10);

    // Expression zero mutes current and future notes until reset.
    FM_Reset();
    FM_Event(0x90, 60, 120);
    FM_Render(mono, stereo, 2048);
    FM_Event(0xb0, 11, 0);
    FM_Event(0x90, 70, 120);
    FM_Render(mono, stereo, 2048);
    assert(!Peak(mono + 2048, 2048) && !Peak(stereo + 2048, 2048));
    FM_Event(0xb0, 121, 0);
    FM_Render(mono, stereo, 2048);
    assert(Peak(mono + 2048, 2048) > 500 && Peak(stereo + 2048, 2048) > 500);

    // A quiet drum on MIDI 9 must give way before melody on MIDI 15.
    FM_Reset();
    FM_Event(0x9f, 60, 120);
    FM_Event(0x99, 35, 1);
    for (int i = 0; i < 8; ++i)
        FM_Event(0x90, 30 + i, 1);
    FM_Render(mono, stereo, 2048);
    assert(Peak(mono + 2048, 2048) > 500);
}

// A single synthetic sine patch. Pan the channel left to distinguish
// compatibility mode from OPL3 while the very same note is held.
static void CheckModes(void)
{
    byte bank[8 + 175 * 36] = "#OPL_II#";
    bank[8 + 4 + 5] = 63;
    bank[8 + 4 + 7] = 0x21;
    bank[8 + 4 + 8] = 0xf0;
    bank[8 + 4 + 9] = 0x0f;
    memcpy(bank + 8 + 36, bank + 8, 36);
    bank[8 + 36 + 4 + 9] = 0;
    memcpy(bank + 8 + 72, bank + 8, 36);
    bank[8 + 72 + 4 + 7] = 0x20;
    const byte panned[] = {
        'M','U','S',26, 10,0, 16,0, 1,0, 0,0, 0,0, 0,0,
        0x40,4,0, 0x90, 60 | 128, 120, 35, 0, 60, 0x60
    };
    I_InitMusic(bank, sizeof(bank) - 1);
    assert(I_MusicMode() == MAC_MIDI);
    I_ShutdownMusic();
    bank[0] = 0;
    I_InitMusic(bank, sizeof(bank));
    assert(I_MusicMode() == MAC_MIDI);
    I_ShutdownMusic();
    bank[0] = '#';
    I_InitMusic(bank, sizeof(bank));
    CheckPolyphony();
    CheckControllers();
    CheckTuning();
    memset(bank, 0, sizeof(bank)); // Simulate a discarded WAD cache entry.
    assert(I_MusicMode() == SB16_CLASSIC);
    I_SetMusicVolume(15);
    CheckHeadroom();
    int song = I_RegisterSong(panned, sizeof(panned));
    assert(song);
    I_PlaySong(song, 0);
    float out[4096] = {0};
    I_MixMusic(out, 2048);
    float peak = 0;
    for (int i = 0; i < 2048; ++i)
    {
        assert(out[2*i] == out[2*i+1]);
        peak = fmaxf(peak, fabsf(out[2*i]));
    }
    assert(peak > 0.01f);

    I_PauseSong(song);
    I_CycleMusicMode();
    assert(I_MusicMode() == SB16_ENHANCED && Render(2048) == 0);
    I_ResumeSong(song);
    memset(out, 0, sizeof(out));
    I_MixMusic(out, 2048);
    peak = 0;
    for (int i = 512; i < 2048; ++i) // Past the crossfade.
    {
        assert(out[2*i+1] == 0);
        peak = fmaxf(peak, fabsf(out[2*i]));
    }
    assert(peak > 0.01f);
    I_CycleMusicMode();
    assert(I_MusicMode() == MAC_MIDI);
    Render(512);
    assert(Render(2048) > 0);
    I_CycleMusicMode();
    assert(I_MusicMode() == SB16_CLASSIC);
    assert(Render(MUSIC_RATE / 4 - 3 * 2048 - 512 - 1) > 0);
    assert(I_QrySongPlaying(song));
    Render(1);
    assert(!I_QrySongPlaying(song));

    I_CycleMusicMode();
    I_PlaySong(song, 1);
    assert(I_MusicMode() == SB16_ENHANCED);
    I_SetMusicVolume(0);
    assert(Render(MUSIC_RATE / 2) == 0 && I_QrySongPlaying(song));
    I_SetMusicVolume(15);
    assert(Render(2048) > 0);
    I_ShutdownMusic();
}

int main(void)
{
    CheckDecoder();
    CheckModes();
    I_InitMusic(NULL, 0);
    assert(I_MusicEnabled() && I_MusicMode() == MAC_MIDI);
    I_CycleMusicMode();
    assert(I_MusicMode() == MAC_MIDI);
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
    I_InitMusic(NULL, 0);
    assert(!I_MusicEnabled() && !I_RegisterSong(tone, sizeof(tone)));
    I_ShutdownMusic();
    puts("Mac music tests passed");
    return 0;
}
