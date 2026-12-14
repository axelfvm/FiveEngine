#include "five_systems.h"
#include "internal/platform.h"
#include <stdlib.h>
#include <string.h>
#include <stdio.h>
#include <stdint.h>
/* F5M1: 4-byte magic, version, vertex count, index count, then 8xf32
 * vertices and u16 indices, little endian. No embedded platform handles. */
FiveMesh five_surface_from_memory(const void *data,size_t bytes){
    if(!data||bytes<16||five_runtime_drawing())return 0;
    uint32_t h[4];memcpy(h,data,16);if(memcmp(h,"F5M1",4)||h[1]!=1||!h[2]||h[2]>65535||!h[3]||h[3]>65535||h[3]%3)return 0;
    size_t expected=16+(size_t)h[2]*sizeof(FiveSurfaceVertex)+(size_t)h[3]*2;if(expected!=bytes||((uintptr_t)data&3))return 0;
    const FiveSurfaceVertex *v=(const void*)((const unsigned char*)data+16);const uint16_t *ix=(const void*)(v+h[2]);
    return five_surface_create(v,h[2],ix,h[3]);
}
FiveMesh five_surface_load(const char *name){
    char path[512];if(!five_runtime_ready()||five_runtime_drawing()||!five_data_path(path,sizeof path,five_runtime_root(),name))return 0;
    FILE *f=fopen(path,"rb");if(!f)return 0;FiveMesh mesh=0;
    if(fseek(f,0,SEEK_END))goto done;
    long n=ftell(f);if(n<16||n>3*1024*1024||fseek(f,0,SEEK_SET))goto done;
    void *data=malloc(n);if(!data)goto done;if(fread(data,1,n,f)==(size_t)n)mesh=five_surface_from_memory(data,n);free(data);
done:fclose(f);return mesh;
}
