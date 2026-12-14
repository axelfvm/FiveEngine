#include "five_terrain.h"
#include "internal/platform.h"
#include <math.h>
#include <string.h>
#include <limits.h>

enum {HD,LOD,COARSE,MAX_PENDING=4};
static FiveTerrainStats latest;
FiveTerrainStats five_terrain_stats(void){return latest;}
static int finite3(FiveVec3 v){return isfinite(v.x)&&isfinite(v.y)&&isfinite(v.z);}
static unsigned page(unsigned n){return (n+4095u)&~4095u;}
static unsigned pixels(const FiveTerrainRange *r){return r->side*r->side*4;}

int five_terrain_init(FiveTerrain *t,FiveWorld *w,const FiveTerrainDesc *d){
    if(!t||!w||!d||!d->tiles||!d->file||!*d->file||!finite3(d->origin)||
       !d->columns||!d->rows||d->columns>4096||d->rows>4096||
       !d->subdivisions||d->subdivisions>1024||!isfinite(d->size)||d->size<=0||
       !isfinite(d->near_distance)||!isfinite(d->mid_distance)||!isfinite(d->hysteresis)||
       d->near_distance<=0||d->hysteresis<0||d->near_distance+d->hysteresis>=d->mid_distance||
       d->mid_distance+d->hysteresis>3*d->size||!d->upload_bytes||five_runtime_drawing())return 0;
    unsigned budget=five_stream_stats().budget_bytes;
    for(unsigned i=0;i<d->columns*d->rows;i++){
        const FiveTerrainTile *tile=d->tiles+i;
        if(!tile->coarse||!tile->material||!tile->heights||!finite3(tile->bounds.min)||!finite3(tile->bounds.max))return 0;
        for(unsigned j=0;j<2;j++){
            const FiveTerrainRange *r=tile->levels+j;
            if(!r->side||r->side>2048||r->side%8||r->mesh_bytes<16||r->mesh_bytes%4||
               r->mesh_bytes>3*1024*1024||r->offset>INT32_MAX-r->mesh_bytes-pixels(r)||
               r->mesh_bytes+pixels(r)>budget||page(r->mesh_bytes-16)>d->mesh_budget||
               five_texture_memory(r->side,r->side)>d->texture_budget||r->mesh_bytes-16>d->upload_bytes||
               pixels(r)>d->upload_bytes)return 0;
        }
    }
    memset(t,0,sizeof *t);
    t->desc=*d;t->world=w;latest=t->stats;
    return 1;
}

/* The surface triangles use the diagonal from (+x,0) to (0,+z). */
int five_terrain_ground(FiveTerrain *t,float x,float z,float *height,FiveVec3 *normal){
    if(!t||!t->world||!height)return 0;
    const FiveTerrainDesc *d=&t->desc;
    t->stats.queries++;
    float u=(x-d->origin.x)/d->size,v=(z-d->origin.z)/d->size;
    if(!(u>=0&&v>=0&&u<d->columns&&v<d->rows)){t->stats.misses++;return 0;}
    unsigned col=(unsigned)u,row=(unsigned)v,n=d->subdivisions;
    u=(u-col)*n;v=(v-row)*n;
    unsigned i=(unsigned)u,j=(unsigned)v;
    if(i>=n)i=n-1;
    if(j>=n)j=n-1;
    const float *a=d->tiles[row*d->columns+col].heights+j*(n+1)+i;
    u-=i;v-=j;
    float dx,dz,h;
    if(u+v<=1){
        dx=a[1]-a[0];dz=a[n+1]-a[0];h=a[0]+u*dx+v*dz;
    }else{
        dx=a[n+2]-a[n+1];dz=a[n+2]-a[1];h=a[n+2]+(u-1)*dx+(v-1)*dz;
    }
    h+=d->origin.y;
    float y=d->size/n,len=sqrtf(dx*dx+y*y+dz*dz);
    if(!isfinite(h)||!isfinite(len)||len<=0){t->stats.misses++;return 0;}
    *height=h;
    if(normal)*normal=(FiveVec3){-dx/len,y/len,-dz/len};
    return 1;
}

int five_terrain_step(FiveTerrain *t,FiveCharacter *body,FiveVec3 move,float dt,float gravity,float step){
    if(!t||!t->world||!body||!isfinite(step)||step<0)return 0;
    FiveCharacter next=*body;
    if(!five_character_step(&next,NULL,0,move,dt,gravity))return 0;
    float h;
    /* Probe intermediate triangles as well as the endpoint on fast moves. */
    float spacing=t->desc.size/t->desc.subdivisions;
    float count=ceilf(2*fmaxf(fabsf(move.x),fabsf(move.z))/spacing);
    if(!isfinite(count)||count>256)return 0;
    for(unsigned i=1;i<(unsigned)count;i++){
        float k=i/count;
        if(!five_terrain_ground(t,body->position.x+k*move.x,body->position.z+k*move.z,&h,NULL))return 0;
        if(h>body->position.y+k*(next.position.y-body->position.y)+step)return 0;
    }
    if(!five_terrain_ground(t,next.position.x,next.position.z,&h,NULL))return 0;
    float rise=h-body->position.y;
    if(rise>step&&next.position.y<h)return 0;
    if(next.velocity.y<=0&&move.y<=0&&(next.position.y<=h||(body->grounded&&rise>=-step))){
        next.position.y=h;next.velocity.y=0;next.grounded=1;
    }else if(next.position.y<h)return 0;
    *body=next;
    return 1;
}

static void cancel(FiveTerrain *t,FiveTerrainSlot *s){
    if(s->blob){five_stream_release(s->blob);s->blob=0;t->stats.pending--;}
    if(s->staged){
        five_mesh_destroy(s->staged);s->staged=0;
        t->stats.mesh_bytes-=s->staged_bytes;s->staged_bytes=0;
    }
}
static void release_detail(FiveTerrain *t,FiveTerrainSlot *s){
    if(!s->mesh)return;
    five_material_destroy(s->material);
    five_texture_destroy(s->texture);
    five_mesh_destroy(s->mesh);
    t->stats.mesh_bytes-=s->mesh_bytes;t->stats.texture_bytes-=s->texture_bytes;
    s->mesh=s->material=s->texture=s->mesh_bytes=s->texture_bytes=0;
    t->stats.evictions++;
}
static void remove_tile(FiveTerrain *t,FiveTerrainSlot *s){
    if(s->entity)five_world_remove(t->world,s->entity);
    cancel(t,s);release_detail(t,s);
    memset(s,0,sizeof *s);
}
void five_terrain_shutdown(FiveTerrain *t){
    if(!t||!t->world||five_runtime_drawing())return;
    for(unsigned i=0;i<FIVE_TERRAIN_SLOTS;i++)remove_tile(t,t->slots+i);
    memset(t,0,sizeof *t);latest=t->stats;
}
static void fallback(FiveTerrain *t,FiveTerrainSlot *s){
    const FiveTerrainTile *tile=t->desc.tiles+s->key;
    FiveObject *o=five_world_get(t->world,s->entity);
    if(o){o->mesh=tile->coarse;o->material=tile->material;}
    cancel(t,s);release_detail(t,s);s->level=COARSE;t->stats.changes++;
}
static void fail(FiveTerrain *t,FiveTerrainSlot *s){
    cancel(t,s);s->failed=1;t->stats.errors++;
}

/* One bounded mesh OR texture promotion per frame. The previous complete pair
 * remains live even when a CRC, allocation or material creation fails. */
static void promote(FiveTerrain *t,FiveTerrainSlot *s){
    const FiveTerrainRange *r=t->desc.tiles[s->key].levels+s->target;
    unsigned bytes=0;
    const unsigned char *data=five_stream_data(s->blob,&bytes);
    if(!data||bytes!=r->mesh_bytes+pixels(r)){fail(t,s);return;}
    if(!s->staged){
        s->staged=five_surface_from_memory(data,r->mesh_bytes);
        if(!s->staged){fail(t,s);return;}
        s->staged_bytes=page(r->mesh_bytes-16);
        t->stats.mesh_bytes+=s->staged_bytes;
        return;
    }
    FiveObject *o=five_world_get(t->world,s->entity);
    if(!o){fail(t,s);return;}
    FiveTexture tex=five_texture_rgba(r->side,r->side,(const uint32_t*)(data+r->mesh_bytes));
    if(!tex){fail(t,s);return;}
    FiveMaterial mat=five_material_create(&(FiveMaterialDesc){.texture=tex,.tint={1,1,1,1},.double_sided=1});
    if(!mat){five_texture_destroy(tex);fail(t,s);return;}
    o->mesh=s->staged;o->material=mat;
    release_detail(t,s);
    s->material=mat;s->texture=tex;s->mesh=s->staged;s->staged=0;
    s->mesh_bytes=s->staged_bytes;s->staged_bytes=0;
    s->texture_bytes=five_texture_memory(r->side,r->side);t->stats.texture_bytes+=s->texture_bytes;
    s->level=s->target;t->stats.changes++;t->stats.loads++;
    cancel(t,s);
}

typedef struct {FiveTerrainSlot *slot;float distance;} Candidate;
static void schedule(FiveTerrain *t,Candidate *q,unsigned count){
    int promoted=0;
    for(unsigned i=0;i<count;i++){
        FiveTerrainSlot *s=q[i].slot;
        if(s->failed||s->target==s->level)continue;
        const FiveTerrainRange *r=t->desc.tiles[s->key].levels+s->target;
        unsigned mesh=s->staged?0:page(r->mesh_bytes-16);
        if(mesh>t->desc.mesh_budget-t->stats.mesh_bytes||
           five_texture_memory(r->side,r->side)>t->desc.texture_budget-t->stats.texture_bytes){
            /* Never ask the worker for a range we cannot promote. */
            t->stats.blocked++;
            for(unsigned j=count;j>i+1;j--){
                FiveTerrainSlot *far=q[j-1].slot;
                if(far->mesh||far->staged){fallback(t,far);return;}
            }
            cancel(t,s);
            continue;
        }
        if(!s->blob&&t->stats.pending<MAX_PENDING){
            s->blob=five_stream_request_checked(t->desc.file,r->offset,r->mesh_bytes+pixels(r),r->crc);
            if(s->blob)t->stats.pending++;
        }
        if(!s->blob||promoted)continue;
        FiveStreamState state=five_stream_state(s->blob);
        if(state==FIVE_STREAM_FAILED||state==FIVE_STREAM_INVALID){fail(t,s);continue;}
        if(state!=FIVE_STREAM_READY)continue;
        promote(t,s);promoted=1;
    }
}
void five_terrain_update(FiveTerrain *t,FiveVec3 eye){
    if(!t||!t->world||five_runtime_drawing()||!finite3(eye))return;
    const FiveTerrainDesc *d=&t->desc;
    float x=(eye.x-d->origin.x)/d->size,z=(eye.z-d->origin.z)/d->size;
    if(!(x>=0&&z>=0&&x<d->columns&&z<d->rows))return;
    int cx=(int)x,cz=(int)z;
    Candidate q[FIVE_TERRAIN_SLOTS];
    unsigned n=0;
    /* A 7x7 toroidal window, independent of the size of the backing catalog. */
    for(unsigned i=0;i<FIVE_TERRAIN_SLOTS;i++){
        FiveTerrainSlot *s=t->slots+i;
        if(!s->entity)continue;
        int dx=(int)(s->key%d->columns)-cx,dz=(int)(s->key/d->columns)-cz;
        if(dx>3||dx< -3||dz>3||dz< -3||!five_world_get(t->world,s->entity))remove_tile(t,s);
    }
    for(int row=cz-3;row<=cz+3;row++)for(int col=cx-3;col<=cx+3;col++){
        if((unsigned)col>=d->columns||(unsigned)row>=d->rows)continue;
        unsigned key=row*d->columns+col;
        const FiveTerrainTile *tile=d->tiles+key;
        FiveTerrainSlot *s=t->slots+(row%7)*7+col%7;
        if(!s->entity){
            FiveVec3 origin={d->origin.x+col*d->size,d->origin.y,d->origin.z+row*d->size};
            FiveObject o={.transform=five_translation(origin),.mesh=tile->coarse,.material=tile->material,.bounds=tile->bounds};
            s->entity=five_world_add(t->world,&o);
            if(!s->entity){t->stats.gaps++;continue;}
            s->key=key;s->level=s->target=COARSE;
        }
        float dx=fmaxf(0,fabsf(x-col-.5f)-.5f),dz=fmaxf(0,fabsf(z-row-.5f)-.5f);
        float distance=sqrtf(dx*dx+dz*dz)*d->size;
        float limits[]={d->near_distance+(s->target==HD?d->hysteresis:0),
                        d->mid_distance+(s->target!=COARSE?d->hysteresis:0)};
        unsigned goal=five_lod_select(distance,limits,3,7);
        if(goal!=s->target){
            cancel(t,s);s->target=goal;s->failed=0;
            if(goal==COARSE&&s->level!=COARSE)fallback(t,s);
        }
        if(goal==COARSE)continue;
        unsigned at=n++;
        while(at&&q[at-1].distance>distance){q[at]=q[at-1];at--;}
        q[at]=(Candidate){s,distance};
    }
    schedule(t,q,n);
    t->stats.hd=t->stats.lod=t->stats.coarse=0;
    for(unsigned i=0;i<FIVE_TERRAIN_SLOTS;i++)if(t->slots[i].entity){
        if(t->slots[i].level==HD)t->stats.hd++;
        else if(t->slots[i].level==LOD)t->stats.lod++;
        else t->stats.coarse++;
    }
    latest=t->stats;
}
void five_terrain_rebase(FiveTerrain *t,FiveVec3 shift){
    if(!t||!t->world||!finite3(shift))return;
    t->desc.origin.x-=shift.x;t->desc.origin.y-=shift.y;t->desc.origin.z-=shift.z;
}
