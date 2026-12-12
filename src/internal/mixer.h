#pragma once
#include <stdint.h>
enum {FIVE_AUDIO_VOICES=16};
typedef struct {const int16_t *samples;unsigned frames,channels,cursor,tag;float left,right;int loop;unsigned instance;} FiveVoice;
typedef struct {FiveVoice voice[FIVE_AUDIO_VOICES];} FiveMixer;
void five_mix(FiveMixer *m,int16_t *out,unsigned frames);
