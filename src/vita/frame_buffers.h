#pragma once
#include <stddef.h>
#include <stdint.h>
/* Per-slot uniform arena. 512 KiB leaves room for precomputed draws. */
#ifndef FIVE_UNIFORM_BYTES
#define FIVE_UNIFORM_BYTES (512u*1024)
#endif
typedef struct {unsigned retired,reclaimed,forced,active,commits,waits,drains,errors,peak,overflows,uniform_peak,uniform_overflows,uniform_reserved;} FrameBufferStats;
typedef void (*FrameRelease)(void *ptr,int id);
/* Outside a scene only. Invalidate the handle immediately, release after GPU use. */
void frame_retire(void *ptr,int id,FrameRelease release);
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
