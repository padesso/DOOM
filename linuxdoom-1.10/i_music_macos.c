// Render the current WAD score on the game thread into the SDL output queue.
// No audio callback touches zone memory, the mixer or the song lifetime.
#include <stdio.h>
#include <stdlib.h>

#include "i_sound.h"
#include "m_argv.h"
#include "mus.h"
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

void I_InitMusic(void)
{
    if (M_CheckParm("-nomusic"))
        return;
    AudioComponentDescription description = {
        .componentType = kAudioUnitType_MusicDevice,
        .componentSubType = kAudioUnitSubType_DLSSynth,
        .componentManufacturer = kAudioUnitManufacturer_Apple
    };
    instrument = AudioComponentFindNext(NULL, &description);
    if (!instrument)
        fprintf(stderr, "Music disabled: Apple DLS synth unavailable\n");
}

int I_MusicEnabled(void)
{
    return instrument != NULL;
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
}

int I_RegisterSong(const void *data, int length)
{
    I_UnRegisterSong(handle);
    if (!instrument || length <= 0)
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

void I_PlaySong(int song, int loop)
{
    if (song != handle || !count)
        return;
    // Start with a clean instrument so controllers and tails cannot leak
    // from the previous score. Looping stays on the same instrument.
    I_StopSong(song);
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
    {
        fprintf(stderr, "Cannot start Apple DLS synth (%d)\n", (int)status);
        CloseSynth();
        return;
    }
    sample_time = 0;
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

static OSStatus AdvanceScore(void)
{
    while (!remaining)
    {
        if (next_event == count)
        {
            if (!looping)
            {
                playing = false;
                return noErr;
            }
            next_event = 0;
            // Release sustained voices and reset channel state before a loop.
            static const uint8_t reset[][3] = {
                {0xb0,64,0}, {0xb0,123,0}, {0xb0,121,0}, {0xe0,0,64},
                {0xb0,0,0}, {0xc0,0,0}, {0xb0,7,100}, {0xb0,10,64}
            };
            for (int ch = 0; ch < 16; ++ch)
                for (size_t i = 0; i < sizeof(reset)/sizeof(reset[0]); ++i)
                {
                    OSStatus status = MusicDeviceMIDIEvent(synth, reset[i][0] | ch,
                                                           reset[i][1], reset[i][2], 0);
                    if (status)
                        return status;
                }
        }
        const mus_event_t *event = &events[next_event++];
        if (event->status)
        {
            OSStatus status = MusicDeviceMIDIEvent(synth, event->status,
                                                   event->data1, event->data2, 0);
            if (status)
                return status;
        }
        remaining = (uint64_t)event->ticks * FRAMES_PER_TICK;
    }
    return noErr;
}

void I_MixMusic(float *stereo, unsigned frames)
{
    float left[RENDER_FRAMES], right[RENDER_FRAMES];
    if (!frames || !playing || suspended)
        return;
    // Process a possible end marker even at an exact output-buffer boundary.
    OSStatus status = AdvanceScore();
    while (!status && playing && frames)
    {
        unsigned n = frames < RENDER_FRAMES ? frames : RENDER_FRAMES;
        if (remaining < n)
            n = (unsigned)remaining;

        struct { UInt32 count; AudioBuffer channels[2]; } buffers = {
            2, {{1, n * sizeof(float), left}, {1, n * sizeof(float), right}}
        };
        AudioTimeStamp time = {.mSampleTime = sample_time, .mFlags = kAudioTimeStampSampleTimeValid};
        AudioUnitRenderActionFlags flags = 0;
        status = AudioUnitRender(synth, &flags, &time, 0, n, (AudioBufferList *)&buffers);
        if (status)
            break;
        for (unsigned i = 0; i < n; ++i)
        {
            *stereo++ += gain * left[i];
            *stereo++ += gain * right[i];
        }
        sample_time += n;
        remaining -= n;
        frames -= n;
        status = AdvanceScore();
    }
    if (status)
    {
        fprintf(stderr, "Stopping music: Apple DLS error %d\n", (int)status);
        I_StopSong(handle);
    }
}
