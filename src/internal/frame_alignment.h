#pragma once
#include <stdint.h>
/* vita2d requests sizeof(vertex)==20 alignment as well as powers of two.
 * Align the absolute GPU address and retain bounded arena ownership. */
static inline int five_frame_aligned_offset(uintptr_t base,unsigned used,unsigned size,unsigned alignment,unsigned capacity,unsigned *offset){
 if(!alignment||alignment>capacity||used>capacity)return 0;
 unsigned remainder=(unsigned)((base+used)%alignment),pad=remainder?alignment-remainder:0;
 if(pad>capacity-used)return 0;
 unsigned start=used+pad;
 if(size>capacity-start)return 0;
 *offset=start;return 1;
}
