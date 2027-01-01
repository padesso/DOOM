// OPL playback for the two FM mixes. Both chips follow the same score.
#ifndef DOOM_MUSIC_OPL_H
#define DOOM_MUSIC_OPL_H

#include <stdint.h>

int FM_LoadBank(const void *data, int length);
void FM_Reset(void);
void FM_Event(uint8_t status, uint8_t key, uint8_t value);
void FM_Render(int16_t *mono, int16_t *stereo, unsigned frames);

#endif
