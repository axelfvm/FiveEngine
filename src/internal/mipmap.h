#pragma once
#include <stddef.h>
#include <stdint.h>
/* Levels of an RGBA8 mip chain: 1 for non-power-of-two or sides below 8. */
unsigned five_mip_levels(unsigned width,unsigned height);
/* Bytes of the chain in the GXM linear layout (rows padded to 8 pixels). */
size_t five_mip_chain_bytes(unsigned width,unsigned height,unsigned levels);
/* Writes levels into out: level 0 copied, then 2x2 rounded averages. */
void five_mip_build(const uint32_t *pixels,unsigned width,unsigned height,unsigned levels,void *out);
int five_texture_mipmaps_enabled(void);
