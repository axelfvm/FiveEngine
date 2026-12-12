#pragma once
#include <stddef.h>
#include <stdint.h>
typedef struct {unsigned active,commits,waits,drains,errors,peak,overflows,uniform_peak,uniform_overflows,uniform_reserved;} FrameBufferStats;
void frame_buffers_begin(int enabled);
void frame_buffers_arm_end(void);
void frame_buffers_finish(void);
/* Only before BeginScene: finish all readers before relocating resident data. */
void frame_buffers_wait_idle(void);
FrameBufferStats frame_buffers_stats(void);
int frame_uniforms_begin(int enabled);
void *frame_uniforms_allocate(unsigned size);
const uint16_t *frame_indices_cached(unsigned owner,unsigned generation,const uint16_t *const *indices,const unsigned *counts,unsigned segments,unsigned total,unsigned *hit);

void frame_buffers_shutdown(void);
