#pragma once
/* Static GPU buffers (meshes) in one CDRAM block, sub-allocated by
 * internal/pool.h. Presenting thread only. NULL from alloc means "use main
 * memory instead" (pool full, disabled or unavailable). */
#ifndef FIVE_CDRAM_POOL_BYTES
#define FIVE_CDRAM_POOL_BYTES (32u*1024*1024)
#endif
typedef struct {unsigned bytes,used,peak,allocations,fallbacks,active;} GpuPoolStats;
void *gpu_pool_alloc(unsigned bytes);
/* Returns 1 when ptr belonged to the pool and was released. */
int gpu_pool_free(void *ptr);
void gpu_pool_shutdown(void);
GpuPoolStats gpu_pool_stats(void);
