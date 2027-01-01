// Render the current WAD score on the game thread into the SDL output queue.
// No audio callback touches zone memory, the mixer or the song lifetime.
#include <math.h>
#include <stdio.h>
#include <stdlib.h>

#include "i_sound.h"
#include "m_argv.h"
#include "mus.h"
#include "music_opl.h"
#include <AudioToolbox/AudioToolbox.h>

enum { FRAMES_PER_TICK = MUSIC_RATE / 140, RENDER_FRAMES = 512 };
_Static_assert(MUSIC_RATE % 140 == 0, "MUS timing needs whole frames");

static AudioComponent instrument;
static AudioUnit synth;
static mus_event_t *events;
static size_t count, next_event;
static uint64_t remaining;
static Float64 sample_time;
static float gain;
static int handle;
static boolean playing, looping, suspended;

static boolean fm;
static music_mode_t mode;
static float mix[MUSIC_MODES];
static unsigned fade;

static void SelectMix(void)
{
    fade = 0;
    for (int m = 0; m < MUSIC_MODES; ++m)
        mix[m] = m == mode;
}

void I_InitMusic(const void *bank, int length)
{
    if (M_CheckParm("-nomusic"))
        return;
    fm = FM_LoadBank(bank, length);
    mode = fm ? SB16_CLASSIC : MAC_MIDI;
    if (!fm)
        fprintf(stderr, "Missing or invalid GENMIDI, FM music unavailable\n");
    AudioComponentDescription description = {
        .componentType = kAudioUnitType_MusicDevice,
        .componentSubType = kAudioUnitSubType_DLSSynth,
        .componentManufacturer = kAudioUnitManufacturer_Apple
    };
    instrument = AudioComponentFindNext(NULL, &description);
    if (!instrument)
        fprintf(stderr, "Apple DLS synth unavailable\n");
}

int I_MusicEnabled(void)
{
    return fm || instrument != NULL;
}

music_mode_t I_MusicMode(void)
{
    return mode;
}

char *I_CycleMusicMode(void)
{
    static char *names[] = {"MUSIC: SB16 CLASSIC", "MUSIC: SB16 ENHANCED", "MUSIC: MAC MIDI"};
    if (fm)
    {
        if (mode == SB16_CLASSIC)
            mode = SB16_ENHANCED;
        else if (mode == SB16_ENHANCED && instrument)
            mode = MAC_MIDI;
        else
            mode = SB16_CLASSIC;
        fade = MUSIC_RATE / 100;
    }
    return names[mode];
}

void I_SetMusicVolume(int volume)
{
    gain = volume < 0 ? 0 : volume > 15 ? 1 : volume / 15.0f;
}

static void CloseSynth(void)
{
    if (synth)
    {
        AudioUnitUninitialize(synth);
        AudioComponentInstanceDispose(synth);
        synth = NULL;
    }
}

void I_StopSong(int song)
{
    if (song != handle)
        return;
    playing = suspended = false;
    CloseSynth();
}

void I_UnRegisterSong(int song)
{
    if (song != handle)
        return;
    I_StopSong(song);
    free(events);
    events = NULL;
    count = 0;
}

void I_ShutdownMusic(void)
{
    I_UnRegisterSong(handle);
    instrument = NULL;
    fm = false;
}

int I_RegisterSong(const void *data, int length)
{
    I_UnRegisterSong(handle);
    if (!I_MusicEnabled() || length <= 0)
        return 0;
    count = MUS_Decode(data, (size_t)length, &events);
    if (!count)
    {
        fprintf(stderr, "Skipping invalid or unsupported MUS score\n");
        return 0;
    }
    handle = handle == INT32_MAX ? 1 : handle + 1;
    return handle;
}

static void DisableMidi(OSStatus status)
{
    fprintf(stderr, "Mac MIDI unavailable: Apple DLS error %d\n", (int)status);
    CloseSynth();
    instrument = NULL;
    if (!fm)
        playing = false;
    else if (mode == MAC_MIDI)
        mode = SB16_CLASSIC;
    SelectMix();
}

static void StartMidi(void)
{
    AudioStreamBasicDescription format = {
        .mSampleRate = MUSIC_RATE,
        .mFormatID = kAudioFormatLinearPCM,
        .mFormatFlags = kAudioFormatFlagsNativeFloatPacked | kAudioFormatFlagIsNonInterleaved,
        .mBytesPerPacket = sizeof(float), .mFramesPerPacket = 1,
        .mBytesPerFrame = sizeof(float), .mChannelsPerFrame = 2,
        .mBitsPerChannel = 32
    };
    OSStatus status = AudioComponentInstanceNew(instrument, &synth);
    if (!status)
        status = AudioUnitSetProperty(synth, kAudioUnitProperty_StreamFormat,
                                      kAudioUnitScope_Output, 0, &format, sizeof(format));
    if (!status)
        status = AudioUnitInitialize(synth);
    if (status)
        DisableMidi(status);
    sample_time = 0;
}

void I_PlaySong(int song, int loop)
{
    if (song != handle || !count)
        return;
    I_StopSong(song);
    if (fm)
        FM_Reset();
    if (instrument)
        StartMidi();
    if (!I_MusicEnabled())
        return;
    SelectMix();
    remaining = next_event = 0;
    looping = loop != 0;
    playing = true;
}

void I_PauseSong(int song)
{
    if (song == handle && playing)
        suspended = true;
}

void I_ResumeSong(int song)
{
    if (song == handle)
        suspended = false;
}

int I_QrySongPlaying(int song)
{
    return song == handle && playing;
}

static void SendEvent(uint8_t status, uint8_t key, uint8_t value)
{
    if (fm)
        FM_Event(status, key, value);
    if (synth)
    {
        OSStatus error = MusicDeviceMIDIEvent(synth, status, key, value, 0);
        if (error)
            DisableMidi(error);
    }
}

static void AdvanceScore(void)
{
    while (playing && !remaining)
    {
        if (next_event == count)
        {
            if (!looping)
            {
                playing = false;
                return;
            }
            next_event = 0;
            // Release sustained voices and reset channel state before a loop.
            static const uint8_t reset[][3] = {
                {0xb0,64,0}, {0xb0,123,0}, {0xb0,121,0}, {0xe0,0,64},
                {0xb0,0,0}, {0xc0,0,0}, {0xb0,7,100}, {0xb0,10,64}
            };
            for (int ch = 0; ch < 16; ++ch)
                for (size_t i = 0; i < sizeof(reset)/sizeof(reset[0]); ++i)
                    SendEvent(reset[i][0] | ch, reset[i][1], reset[i][2]);
        }
        const mus_event_t *event = &events[next_event++];
        if (event->status)
            SendEvent(event->status, event->data1, event->data2);
        remaining = (uint64_t)event->ticks * FRAMES_PER_TICK;
    }
}

static void RenderMidi(float *left, float *right, unsigned n)
{
    struct { UInt32 count; AudioBuffer channels[2]; } buffers = {
        2, {{1, n * sizeof(float), left}, {1, n * sizeof(float), right}}
    };
    AudioTimeStamp time = {.mSampleTime = sample_time, .mFlags = kAudioTimeStampSampleTimeValid};
    AudioUnitRenderActionFlags flags = 0;
    OSStatus status = AudioUnitRender(synth, &flags, &time, 0, n, (AudioBufferList *)&buffers);
    if (status)
        DisableMidi(status);
    sample_time += n;
}

// Keep normal transients unchanged. Compress unusually loud mixes smoothly
// toward 7/8 full scale to leave some headroom for the effects bus.
static float MusicSample(float value)
{
    float excess = fabsf(value) - 0.625f;
    if (excess <= 0)
        return value;
    return copysignf(0.625f + excess / (1 + 4 * excess), value);
}

void I_MixMusic(float *stereo, unsigned frames)
{
    float left[RENDER_FRAMES], right[RENDER_FRAMES];
    int16_t classic[2 * RENDER_FRAMES], enhanced[2 * RENDER_FRAMES];
    if (!frames || !playing || suspended)
        return;
    AdvanceScore();
    while (playing && frames)
    {
        unsigned n = frames < RENDER_FRAMES ? frames : RENDER_FRAMES;
        if (remaining < n)
            n = (unsigned)remaining;

        // Keep held notes, release tails and controller state in sync even
        // on the muted synths. A 10 ms crossfade also handles rapid presses.
        if (fm)
            FM_Render(classic, enhanced, n);
        if (synth)
            RenderMidi(left, right, n);
        for (unsigned i = 0; i < n; ++i)
        {
            if (fade)
            {
                for (int m = 0; m < MUSIC_MODES; ++m)
                    mix[m] += ((m == mode) - mix[m]) / fade;
                --fade;
            }
            float l = synth ? mix[MAC_MIDI] * left[i] : 0;
            float r = synth ? mix[MAC_MIDI] * right[i] : 0;
            if (fm)
            {
                // Match DLS approximately. Hard-panned OPL3 voices put
                // less energy in the stereo mix than dual-mono OPL2.
                float mono = 2.0f * mix[SB16_CLASSIC] * classic[2*i];
                float wide = 2.5f * mix[SB16_ENHANCED];
                l += (mono + wide * enhanced[2*i]) / 32768.0f;
                r += (mono + wide * enhanced[2*i+1]) / 32768.0f;
            }
            *stereo++ += MusicSample(gain * l);
            *stereo++ += MusicSample(gain * r);
        }
        remaining -= n;
        frames -= n;
        // Process end markers even at an exact output-buffer boundary.
        AdvanceScore();
    }
}
