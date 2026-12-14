#pragma once
/* Bounded first-fit range allocator. Offsets and sizes are multiples of the
 * granule; freed neighbours coalesce. No platform calls, no allocation. */
enum {FIVE_POOL_BLOCKS=512};
typedef struct {unsigned offset,size,used;} FivePoolBlock;
typedef struct {
    FivePoolBlock blocks[FIVE_POOL_BLOCKS];
    unsigned count,size,granule,used,peak,failures;
} FivePool;
int five_pool_init(FivePool *pool,unsigned size,unsigned granule);
/* Returns 1 and the block offset, or 0 when no free range fits. */
int five_pool_alloc(FivePool *pool,unsigned size,unsigned *offset);
/* Returns 1 when offset was the start of a used block. */
int five_pool_free(FivePool *pool,unsigned offset);
