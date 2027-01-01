// In-memory playback events decoded from a WAD music lump.
#ifndef DOOM_MUS_H
#define DOOM_MUS_H

#include <stddef.h>
#include <stdint.h>

typedef struct
{
    uint8_t status, data1, data2;
    uint32_t ticks;  // Delay after this event at 140 Hz.
} mus_event_t;

// Returns the number of events. The caller owns *events on success.
// Invalid, empty or zero-duration scores return zero with *events set to NULL.
size_t MUS_Decode(const uint8_t *data, size_t length, mus_event_t **events);

#endif
