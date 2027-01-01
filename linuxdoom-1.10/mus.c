// MUS event layout and controller mapping: https://moddingwiki.shikadi.net/wiki/MUS_Format
#include "mus.h"

#include <stdlib.h>
#include <string.h>

static unsigned Read16(const uint8_t *p)
{
    return p[0] | (p[1] << 8);
}

static int ReadEvent(const uint8_t **cursor, const uint8_t *end,
                     uint8_t velocity[16], mus_event_t *event)
{
    static const uint8_t controllers[] = {0, 0, 1, 7, 10, 11, 91, 93, 64, 67,
                                          120, 123, 126, 127, 121};
    const uint8_t *p = *cursor;
    unsigned descriptor = *p++;
    unsigned channel = descriptor & 15;
    // Swap the percussion channel with MIDI's channel 10 (zero-based 9).
    unsigned midi = channel == 15 ? 9 : channel == 9 ? 15 : channel;
    unsigned type = (descriptor >> 4) & 7;
    if (type != 5 && p == end)
        return 0;

    switch (type)
    {
        case 0: // Release
            event->status = 0x80 | midi;
            event->data1 = *p++;
            break;
        case 1: // Note with optional new velocity
            event->status = 0x90 | midi;
            event->data1 = *p & 127;
            if (*p++ & 128)
            {
                if (p == end)
                    return 0;
                velocity[channel] = *p++;
            }
            event->data2 = velocity[channel];
            break;
        case 2: // Expand 8-bit bend to the MIDI 14-bit range.
            event->status = 0xe0 | midi;
            event->data1 = (*p & 1) << 6;
            event->data2 = *p++ >> 1;
            break;
        case 3: // System controller
            if (*p < 10 || *p > 14)
                return 0;
            event->status = 0xb0 | midi;
            event->data1 = controllers[*p++];
            break;
        case 4: // Program change or controller
            if (end - p < 2 || *p > 9)
                return 0;
            if (*p == 0)
            {
                event->status = 0xc0 | midi;
                event->data1 = p[1];
            }
            else
            {
                event->status = 0xb0 | midi;
                event->data1 = controllers[*p];
                event->data2 = p[1];
            }
            p += 2;
            break;
        case 5: // Measure marker, possibly followed by a delay
            break;
        default:
            return 0;
    }
    if (event->data1 > 127 || event->data2 > 127)
        return 0;

    if (descriptor & 128)
    {
        unsigned b;
        do
        {
            if (p == end || event->ticks > (UINT32_MAX >> 7))
                return 0;
            b = *p++;
            event->ticks = (event->ticks << 7) | (b & 127);
        } while (b & 128);
    }
    *cursor = p;
    return 1;
}

size_t MUS_Decode(const uint8_t *data, size_t length, mus_event_t **events)
{
    *events = NULL;
    if (!data || length < 16 || memcmp(data, "MUS\x1a", 4))
        return 0;
    unsigned size = Read16(data + 4);
    unsigned start = Read16(data + 6);
    if (!size || start < 16 + 2 * Read16(data + 12)
        || start > length || size > length - start)
        return 0;

    // The 16-bit score length bounds the allocation. Each event takes at
    // least one byte. Validate the entire stream before sending anything.
    mus_event_t *decoded = calloc(size, sizeof(*decoded));
    if (!decoded)
        return 0;
    uint8_t velocity[16];
    memset(velocity, 127, sizeof(velocity));
    const uint8_t *p = data + start;
    const uint8_t *end = p + size;
    size_t count = 0;
    int has_delay = 0;
    while (p < end)
    {
        if (((*p >> 4) & 7) == 6)
        {
            if (!has_delay)
                break; // A loop must always advance the audio clock.
            *events = decoded;
            return count;
        }
        if (!ReadEvent(&p, end, velocity, &decoded[count]))
            break;
        has_delay |= decoded[count++].ticks != 0;
    }
    free(decoded);
    return 0;
}
