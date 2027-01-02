// GENMIDI instruments and DMX-style voice handling. See the driver notes in
// https://github.com/chocolate-doom/chocolate-doom/blob/master/src/i_oplmusic.c
#include "music_opl.h"
#include "i_sound.h"
#include "third_party/nuked-opl3/opl3.h"

#include <math.h>
#include <string.h>

enum { PATCH_SIZE = 36, FIXED_NOTE = 1, TWO_VOICES = 4, DRUMS = 9 };
static uint8_t bank[128 + 47][PATCH_SIZE];

typedef struct
{
    int program, volume, expression, pan, bend;
    boolean sustain;
} channel_t;

typedef struct
{
    channel_t *channel;
    const uint8_t *patch;
    int key, velocity, pitch, high;
    boolean secondary, held, releasing;
    unsigned age;
} voice_t;

typedef struct
{
    opl3_chip chip;
    voice_t voices[18];
    int limit;
    unsigned clock;
} fm_t;

static channel_t channels[16];
static fm_t classic, enhanced;

int FM_LoadBank(const void *data, int length)
{
    if (!data || length < (int)sizeof(bank) + 8 || memcmp(data, "#OPL_II#", 8))
        return 0;
    // The original lump can be evicted from the WAD cache.
    memcpy(bank, (const uint8_t *)data + 8, sizeof(bank));
    return 1;
}

static void ResetChip(fm_t *fm, int limit)
{
    fm->limit = limit;
    fm->clock = 0;
    memset(fm->voices, 0, sizeof(fm->voices));
    OPL3_Reset(&fm->chip, MUSIC_RATE);
    // Enable output gating on both chips so expression zero is silent.
    // Classic still limits voices, waveforms and pan to OPL2 capabilities.
    OPL3_WriteReg(&fm->chip, 0x105, 1);
    OPL3_WriteReg(&fm->chip, 0x01, 0x20);
}

void FM_Reset(void)
{
    ResetChip(&classic, 9);
    ResetChip(&enhanced, 18);
    for (int i = 0; i < 16; ++i)
        channels[i] = (channel_t){.volume = 100, .expression = 127, .pan = 64};
}

// The second bank repeats nine channels at +0x100. Each group of three
// modulators is followed by its three carriers, then two unused slots.
static int ChannelReg(int i)
{
    return (i / 9) * 0x100 + i % 9;
}

static int OperatorReg(int i)
{
    return (i / 9) * 0x100 + (i % 9 / 3) * 8 + i % 3;
}

static void SetOperator(fm_t *fm, int reg, const uint8_t *op)
{
    OPL3_WriteRegBuffered(&fm->chip, reg + 0x20, op[0]);
    OPL3_WriteRegBuffered(&fm->chip, reg + 0x60, op[1]);
    OPL3_WriteRegBuffered(&fm->chip, reg + 0x80, op[2]);
    OPL3_WriteRegBuffered(&fm->chip, reg + 0xe0, op[3] & (fm->limit == 9 ? 3 : 7));
}

static int VolumeCurve(int value)
{
    // Approximate DMX's velocity response with linear interpolation.
    static const int levels[] = {0, 25, 50, 73, 89, 101, 112, 120, 127};
    int i = value / 16;
    return levels[i] + ((levels[i + 1] - levels[i]) * (value % 16) + 8) / 16;
}

static void SetLevel(fm_t *fm, int i)
{
    voice_t *v = &fm->voices[i];
    const uint8_t *p = v->patch;
    int volume = (v->channel->volume * v->channel->expression + 63) / 127;
    int level = 63 - (VolumeCurve(v->velocity) * (VolumeCurve(volume) + 1) / 256);
    int mod = p[5] & 63;
    if ((p[6] & 1) && mod < level) // Additive patches have two audible operators.
        mod = level;
    int reg = 0x40 + OperatorReg(i);
    OPL3_WriteRegBuffered(&fm->chip, reg, (p[4] & 0xc0) | mod);
    OPL3_WriteRegBuffered(&fm->chip, reg + 3, (p[11] & 0xc0) | level);
}

static void SetPan(fm_t *fm, int i)
{
    voice_t *v = &fm->voices[i];
    int pan = fm->limit == 9 ? 64 : v->channel->pan;
    int output = pan <= 48 ? 0x10 : pan >= 96 ? 0x20 : 0x30;
    if (!v->channel->expression || !v->channel->volume)
        output = 0;
    OPL3_WriteRegBuffered(&fm->chip, 0xc0 + ChannelReg(i), (v->patch[6] & 15) | output);
}

static void SetPitch(fm_t *fm, int i)
{
    voice_t *v = &fm->voices[i];
    // Pitch is in 1/32 semitones. DMX starts block 1 just below note 19.
    int pitch = v->pitch + v->channel->bend;
    if (pitch < -64)
        pitch = -64;
    int block = (pitch - 220) / (12 * 32);
    if (block > 7)
        block = 7;
    // DMX tunes the oscillator to twice concert pitch. GENMIDI encodes
    // a half-rate operator as multiplier 0 (e.g. the piano carrier).
    int fnum = (int)(345 * exp2(pitch / 384.0 - block));
    if (fnum > 1023)
        fnum = 1023;
    v->high = (block << 2) | (fnum >> 8);
    int reg = ChannelReg(i);
    OPL3_WriteRegBuffered(&fm->chip, reg + 0xa0, fnum & 255);
    OPL3_WriteRegBuffered(&fm->chip, reg + 0xb0, v->high | 0x20);
}

static void Release(fm_t *fm, int i)
{
    voice_t *v = &fm->voices[i];
    OPL3_WriteRegBuffered(&fm->chip, 0xb0 + ChannelReg(i), v->high);
    v->releasing = true;
    v->age = ++fm->clock;
}

// A key-off alone can leave a slow or infinite release. Keep ownership
// until reuse so All Sound Off can also damp previously released notes.
static void Silence(fm_t *fm, int i)
{
    voice_t *v = &fm->voices[i];
    if (!v->releasing)
        Release(fm, i);
    OPL3_WriteRegBuffered(&fm->chip, 0xc0 + ChannelReg(i), v->patch[6] & 15);
    for (int op = OperatorReg(i); op <= OperatorReg(i) + 3; op += 3)
    {
        OPL3_WriteRegBuffered(&fm->chip, 0x40 + op, 63);
        OPL3_WriteRegBuffered(&fm->chip, 0x80 + op, 0x0f);
    }
    v->channel = NULL;
}

static int PriorityIndex(const voice_t *v)
{
    // Undo the decoder's MIDI percussion swap to rank original MUS channels.
    int ch = (int)(v->channel - channels);
    return ch == DRUMS ? 15 : ch == 15 ? DRUMS : ch;
}

// Use the longest idle slot first so released notes have time to decay.
// Under pressure give up a doubled voice, then a lower priority channel.
static int Allocate(fm_t *fm, int secondary)
{
    int free_slot = -1, victim = 0;
    for (int i = 0; i < fm->limit; ++i)
    {
        voice_t *v = &fm->voices[i], *old = &fm->voices[victim];
        if (!v->channel || v->releasing)
        {
            if (free_slot < 0 || v->age < fm->voices[free_slot].age)
                free_slot = i;
        }
        else if (old->channel && (v->secondary > old->secondary ||
                 (v->secondary == old->secondary && PriorityIndex(v) >= PriorityIndex(old))))
            victim = i;
    }
    if (free_slot >= 0 || secondary)
        return free_slot;
    Release(fm, victim);
    return victim;
}

static void StartNote(fm_t *fm, int ch, int key, int velocity)
{
    if (ch == DRUMS && (key < 35 || key > 81))
        return;
    channel_t *c = &channels[ch];
    const uint8_t *instrument = bank[ch == DRUMS ? 128 + key - 35 : c->program];
    int parts = (instrument[0] & TWO_VOICES) ? 2 : 1;
    for (int part = 0; part < parts; ++part)
    {
        int i = Allocate(fm, part);
        if (i < 0)
            return;
        const uint8_t *p = instrument + 4 + part * 16;
        int offset = (int16_t)(p[14] | (p[15] << 8));
        int note = (instrument[0] & FIXED_NOTE) ? instrument[3] : (ch == DRUMS ? 60 : key) + offset;
        if (note < 0)
            note = (note % 12 + 12) % 12;
        if (note > 95)
            note = 84 + note % 12;
        fm->voices[i] = (voice_t){
            .channel = c, .patch = p, .key = key, .velocity = velocity,
            .secondary = part, .pitch = note * 32 + (part ? instrument[2] / 2 - 64 : 0)
        };
        SetOperator(fm, OperatorReg(i), p);
        SetOperator(fm, OperatorReg(i) + 3, p + 7);
        SetLevel(fm, i);
        SetPan(fm, i);
        SetPitch(fm, i);
    }
}

static void UpdateVoices(fm_t *fm, int ch, int type, int key, int value)
{
    if (type == 0x90 && value)
    {
        StartNote(fm, ch, key, value);
        return;
    }
    channel_t *c = &channels[ch];
    for (int i = 0; i < fm->limit; ++i)
    {
        voice_t *v = &fm->voices[i];
        if (v->channel != c)
            continue;
        if (type == 0xb0 && key == 120)
        {
            Silence(fm, i);
            continue;
        }
        if (type == 0xb0 && (key == 7 || key == 11 || key == 121))
        {
            SetLevel(fm, i);
            SetPan(fm, i);
        }
        if (v->releasing)
            continue;
        if (((type == 0x80 || type == 0x90) && v->key == key)
            || (type == 0xb0 && key == 123))
        {
            if (c->sustain)
                v->held = true;
            else
                Release(fm, i);
        }
        else if (type == 0xe0)
            SetPitch(fm, i);
        else if (type == 0xb0)
        {
            if (key == 10)
                SetPan(fm, i);
            if (key == 121)
                SetPitch(fm, i);
            if (v->held && !c->sustain)
                Release(fm, i);
        }
    }
}

void FM_Event(uint8_t status, uint8_t key, uint8_t value)
{
    if (key > 127 || value > 127)
        return;
    int type = status & 0xf0, ch = status & 15;
    channel_t *c = &channels[ch];
    if (type == 0xc0)
    {
        c->program = key;
        return;
    }
    if (type == 0xe0)
        c->bend = value - 64;
    if (type == 0xb0)
    {
        switch (key)
        {
            case 7: c->volume = value; break;
            case 10: c->pan = value; break;
            case 11: c->expression = value; break;
            case 64: c->sustain = value >= 64; break;
            case 121:
                c->sustain = false;
                c->bend = 0;
                c->pan = 64;
                c->expression = 127;
                break;
            default: break;
        }
    }
    UpdateVoices(&classic, ch, type, key, value);
    UpdateVoices(&enhanced, ch, type, key, value);
}

void FM_Render(int16_t *mono, int16_t *stereo, unsigned frames)
{
    // Both emulator outputs are interleaved. Use only the left lane of
    // the compatibility chip to avoid the hardware's one-sample skew.
    OPL3_GenerateStream(&classic.chip, mono, frames);
    OPL3_GenerateStream(&enhanced.chip, stereo, frames);
}
