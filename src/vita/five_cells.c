#include "five_systems.h"
#include "internal/platform.h"
#include <math.h>
#include <string.h>
int five_world_stream_init(FiveWorldStream *s,FiveWorld *w,const FiveCellDesc *cells,unsigned n,unsigned budget){
    if(!s||!w||!cells||!n||n>FIVE_CELL_CAPACITY||budget<4096)return 0;
    for(unsigned i=0;i<n;i++){
        const FiveCellDesc *c=cells+i;
        if(!c->name||c->bytes<16||!isfinite(c->center.x)||!isfinite(c->center.y)||!isfinite(c->center.z)||!isfinite(c->load_distance)||!isfinite(c->unload_distance)||c->load_distance<=0||c->unload_distance<c->load_distance)return 0;
    }
    memset(s,0,sizeof *s);s->world=w;s->cells=cells;s->count=n;s->gpu_budget=budget;return 1;
}
static void unload(FiveWorldStream *s,unsigned i){
    FiveCellState *a=s->state+i;if(a->entity)five_world_remove(s->world,a->entity);
    if(a->mesh)five_mesh_destroy(a->mesh);
    if(a->blob)five_stream_release(a->blob);
    s->gpu_used-=a->gpu_bytes;memset(a,0,sizeof *a);
}
void five_world_stream_update(FiveWorldStream *s,FiveVec3 eye,unsigned uploads){
    if(!s||!s->world||five_runtime_drawing()||!isfinite(eye.x)||!isfinite(eye.y)||!isfinite(eye.z))return;
    if(uploads>4)uploads=4;
    /* Unload first so requests can use released cache slots in this update. */
    for(unsigned i=0;i<s->count;i++){const FiveCellDesc *c=s->cells+i;float dx=eye.x-(c->center.x-s->offset.x),dy=eye.y-(c->center.y-s->offset.y),dz=eye.z-(c->center.z-s->offset.z);
        if(dx*dx+dy*dy+dz*dz>c->unload_distance*c->unload_distance)unload(s,i);
    }
    for(unsigned i=0;i<s->count;i++){
        const FiveCellDesc *c=s->cells+i;FiveCellState *a=s->state+i;
        float dx=eye.x-(c->center.x-s->offset.x),dy=eye.y-(c->center.y-s->offset.y),dz=eye.z-(c->center.z-s->offset.z);
        if(a->mesh||a->failed||dx*dx+dy*dy+dz*dz>c->load_distance*c->load_distance)continue;
        if(!a->blob)a->blob=five_stream_request(c->name,c->offset,c->bytes);
        if(!a->blob)continue;
        FiveStreamState state=five_stream_state(a->blob);
        if(state==FIVE_STREAM_FAILED){five_stream_release(a->blob);a->blob=0;a->failed=1;continue;}
        if(state!=FIVE_STREAM_READY||!uploads)continue;
        unsigned bytes=0;const void *data=five_stream_data(a->blob,&bytes);uint32_t h[4];
        if(!data||bytes<16){a->failed=1;five_stream_release(a->blob);a->blob=0;continue;}
        memcpy(h,data,16);
        if(memcmp(h,"F5M1",4)||h[1]!=1||!h[2]||h[2]>65535||h[3]>65535){a->failed=1;five_stream_release(a->blob);a->blob=0;continue;}
        unsigned gpu=(h[2]*sizeof(FiveSurfaceVertex)+h[3]*2u+4095u)&~4095u;if(gpu>s->gpu_budget-s->gpu_used)continue;
        uploads--;a->mesh=five_surface_from_memory(data,bytes);five_stream_release(a->blob);a->blob=0;
        if(!a->mesh){a->failed=1;continue;}
        FiveObject object=c->object;object.mesh=a->mesh;
        object.transform.m[12]-=s->offset.x;object.transform.m[13]-=s->offset.y;object.transform.m[14]-=s->offset.z;
        a->entity=five_world_add(s->world,&object);
        if(!a->entity){five_mesh_destroy(a->mesh);a->mesh=0;continue;}
        a->gpu_bytes=gpu;s->gpu_used+=gpu;
    }
}
void five_world_stream_shutdown(FiveWorldStream *s){if(!s||!s->world||five_runtime_drawing())return;for(unsigned i=0;i<s->count;i++)unload(s,i);memset(s,0,sizeof *s);}
void five_world_stream_rebase(FiveWorldStream *s,FiveVec3 shift){
    if(!s||!isfinite(shift.x)||!isfinite(shift.y)||!isfinite(shift.z))return;
    s->offset.x+=shift.x;s->offset.y+=shift.y;s->offset.z+=shift.z;
}
