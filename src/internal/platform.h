#pragma once
#include "five_systems.h"
int five_runtime_ready(void);
int five_runtime_drawing(void);
const char *five_runtime_root(void);
void five_runtime_error(void);
void five_render_detach_world(const FiveWorld *world);
int five_content_read(const char *name,void **data,size_t *bytes);
void five_audio_release_voices(const uint32_t *voices,unsigned count);
