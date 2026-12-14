/* Mip chains for RGBA8 textures. Levels are stored one after another in the
 * GXM linear layout: each row is padded to a multiple of 8 pixels. Chains stop
 * at a 4-pixel minimum side; non-power-of-two or small textures keep one level. */
#include "five_systems.h"
#include "internal/mipmap.h"
#include <string.h>

static unsigned pad8(unsigned w){return (w+7u)&~7u;}
static int power_of_two(unsigned v){return v&&!(v&(v-1));}
unsigned five_mip_levels(unsigned width,unsigned height){
    if(!power_of_two(width)||!power_of_two(height)||width<8||height<8)return 1;
    unsigned levels=1;
    while(width>4&&height>4){width/=2;height/=2;levels++;}
    return levels;
}
size_t five_mip_chain_bytes(unsigned width,unsigned height,unsigned levels){
    size_t bytes=0;
    for(unsigned l=0;l<levels;l++){bytes+=(size_t)pad8(width)*height*4;width=width>1?width/2:1;height=height>1?height/2:1;}
    return bytes;
}
/* Rounded average of four RGBA8 texels, per channel. */
static uint32_t average(uint32_t a,uint32_t b,uint32_t c,uint32_t d){
    uint32_t out=0;
    for(unsigned shift=0;shift<32;shift+=8){
        unsigned sum=((a>>shift)&255)+((b>>shift)&255)+((c>>shift)&255)+((d>>shift)&255);
        out|=(uint32_t)((sum+2)/4)<<shift;
    }
    return out;
}
void five_mip_build(const uint32_t *pixels,unsigned width,unsigned height,unsigned levels,void *out){
    unsigned char *level=out;
    for(unsigned y=0;y<height;y++)memcpy(level+(size_t)y*pad8(width)*4,pixels+(size_t)y*width,width*4);
    for(unsigned l=1;l<levels;l++){
        const unsigned char *previous=level;unsigned pw=width,ph=height;
        level+=(size_t)pad8(pw)*ph*4;width=pw/2;height=ph/2;
        for(unsigned y=0;y<height;y++){
            const uint32_t *r0=(const uint32_t*)(previous+(size_t)(2*y)*pad8(pw)*4),*r1=(const uint32_t*)(previous+(size_t)(2*y+1)*pad8(pw)*4);
            uint32_t *dst=(uint32_t*)(level+(size_t)y*pad8(width)*4);
            for(unsigned x=0;x<width;x++)dst[x]=average(r0[2*x],r0[2*x+1],r1[2*x],r1[2*x+1]);
        }
    }
}
static int mipmaps_enabled=1;
void five_texture_mipmaps(int enabled){mipmaps_enabled=enabled!=0;}
int five_texture_mipmaps_enabled(void){return mipmaps_enabled;}
unsigned five_texture_memory(unsigned width,unsigned height){
    unsigned levels=mipmaps_enabled?five_mip_levels(width,height):1;
    size_t bytes=five_mip_chain_bytes(width,height,levels);
    return (unsigned)((bytes+4095u)&~(size_t)4095u);
}
