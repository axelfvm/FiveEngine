#include "five_city.h"
#include "internal/platform.h"
#include "internal/content.h"
#include <math.h>
#include <string.h>
#include <limits.h>

_Static_assert(sizeof(FiveCityRecord)==96&&sizeof(FiveBounds)==24,"F5C1 ABI");
enum { EMPTY, DIRECTORY, SOLIDS, ATLAS, GEOMETRY, MAX_PENDING=4 };
static FiveCityStats latest;
FiveCityStats five_city_stats(void){return latest;}
static int finite3(FiveVec3 v){return isfinite(v.x)&&isfinite(v.y)&&isfinite(v.z);}
static unsigned aligned(unsigned bytes){return (bytes+4095u)&~4095u;}
static FiveCityPage *slot(FiveCity *c,unsigned col,unsigned row){
    return c->pages+(row%7)*7+col%7;
}
int five_city_init(FiveCity *c,FiveWorld *world,const FiveCityDesc *d){
    if(!c||!world||!d||!d->file||!*d->file||!d->columns||!d->rows||
       d->columns>4096||d->rows>4096||!finite3(d->origin)||!isfinite(d->size)||d->size<=0||
       !isfinite(d->near_distance)||!isfinite(d->mid_distance)||!isfinite(d->hysteresis)||
       d->near_distance<=0||d->hysteresis<0||d->near_distance+d->hysteresis>=d->mid_distance||
       d->mid_distance+d->hysteresis>3*d->size||d->mesh_budget<4096||d->texture_budget<4096||
       !d->upload_bytes||!five_stream_running()||five_runtime_drawing())return 0;
    char path[512];
    if(!five_data_path(path,sizeof path,five_runtime_root(),d->file))return 0;
    memset(c,0,sizeof *c);c->world=world;c->desc=*d;latest=c->stats;
    return 1;
}
static void cancel(FiveCity *c,FiveCityPage *p){
    if(p->blob){five_stream_release(p->blob);p->blob=0;c->stats.pending--;}
}
static void detach(FiveCity *c,FiveCityPage *p){
    cancel(c,p);
    if(p->entity)five_world_remove(c->world,p->entity);
    if(p->mesh){five_mesh_destroy(p->mesh);c->stats.mesh_bytes-=p->bytes;}
    if(p->atlas){
        FiveCityAtlas *a=c->atlases+p->atlas-1;
        if(!--a->refs){
            five_material_destroy(a->material);five_texture_destroy(a->texture);
            c->stats.texture_bytes-=a->bytes;c->stats.atlases--;
            memset(a,0,sizeof *a);
        }
    }
    c->stats.evictions++;
    memset(p,0,sizeof *p);
}
void five_city_shutdown(FiveCity *c){
    if(!c||!c->world||five_runtime_drawing())return;
    for(unsigned i=0;i<FIVE_CITY_SLOTS;i++)if(c->pages[i].phase)detach(c,c->pages+i);
    memset(c,0,sizeof *c);latest=c->stats;
}
static int valid_range(const FiveCity *c,FiveCityRange r,unsigned budget){
    return r.offset>=c->desc.rows*c->desc.columns*sizeof(FiveCityRecord)&&r.bytes&&
        r.bytes<=budget&&r.offset<=INT32_MAX-r.bytes;
}
static int valid_record(const FiveCity *c,const FiveCityRecord *r,unsigned key){
    unsigned budget=five_stream_stats().budget_bytes;
    if(r->magic!=0x31433546u||r->key!=key||
       (five_crc32_step(UINT32_MAX,r,92)^UINT32_MAX)!=r->crc||
       !isfinite(r->floor)||!isfinite(r->top)||r->top<=r->floor||
       !r->side||r->side>2048||r->side%8||r->atlas.bytes!=r->side*r->side*4||
       !valid_range(c,r->atlas,budget)||r->atlas.bytes>c->desc.upload_bytes||
       aligned(r->atlas.bytes)>c->desc.texture_budget||
       r->solids.bytes%sizeof(FiveBounds)||r->solids.bytes>sizeof c->pages[0].boxes||
       (r->solids.bytes&&!valid_range(c,r->solids,budget)))return 0;
    for(unsigned i=0;i<3;i++){
        FiveCityRange m=r->levels[i];
        if(!valid_range(c,m,budget)||m.bytes<16||m.bytes-16>c->desc.upload_bytes||
           aligned(m.bytes-16)>c->desc.mesh_budget)return 0;
    }
    return 1;
}
static int same_atlas(const FiveCityAtlas *a,const FiveCityRecord *r){
    return a->refs&&a->side==r->side&&!memcmp(&a->range,&r->atlas,sizeof a->range);
}
static unsigned find_atlas(FiveCity *c,FiveCityPage *p){
    for(unsigned i=0;i<FIVE_CITY_ATLASES;i++)if(same_atlas(c->atlases+i,&p->record)){
        c->atlases[i].refs++;c->stats.atlas_hits++;
        p->atlas=i+1;p->phase=GEOMETRY;cancel(c,p);return 1;
    }
    return 0;
}
static int open_atlas(FiveCity *c,FiveCityPage *p,const void *data){
    FiveCityRecord *r=&p->record;
    unsigned size=five_texture_memory(r->side,r->side),i=0;
    while(i<FIVE_CITY_ATLASES&&c->atlases[i].refs)i++;
    if(i==FIVE_CITY_ATLASES||size>c->desc.texture_budget-c->stats.texture_bytes)return 0;
    FiveTexture tex=five_texture_rgba(r->side,r->side,data);
    if(!tex)return 0;
    FiveMaterial mat=five_material_create(&(FiveMaterialDesc){.texture=tex,.tint={1,1,1,1},.double_sided=1});
    if(!mat){five_texture_destroy(tex);return 0;}
    c->atlases[i]=(FiveCityAtlas){r->atlas,r->side,1,size,tex,mat};
    c->stats.texture_bytes+=size;c->stats.atlases++;c->stats.atlas_loads++;
    if(c->stats.texture_bytes>c->stats.peak_texture)c->stats.peak_texture=c->stats.texture_bytes;
    p->atlas=i+1;p->phase=GEOMETRY;
    return 1;
}
static int install(FiveCity *c,FiveCityPage *p,const void *data,unsigned bytes){
    unsigned cost=aligned(bytes-16);
    if(cost>c->desc.mesh_budget-c->stats.mesh_bytes)return 0;
    FiveMesh mesh=five_surface_from_memory(data,bytes);
    if(!mesh)return 0;
    FiveObject *o=five_world_get(c->world,p->entity);
    if(!o){
        FiveVec3 origin=c->desc.origin;
        float size=c->desc.size;
        origin.x+=size*(p->key%c->desc.columns);
        origin.z+=size*(p->key/c->desc.columns);
        FiveObject object={.transform=five_translation(origin),.mesh=mesh,
            .material=c->atlases[p->atlas-1].material,
            .bounds={{-.125f,p->record.floor-.125f,-.125f},{size+.125f,p->record.top,size+.125f}}};
        p->entity=five_world_add(c->world,&object);
        if(!p->entity){five_mesh_destroy(mesh);return 0;}
    }else o->mesh=mesh;
    c->stats.mesh_bytes+=cost;
    if(c->stats.mesh_bytes>c->stats.peak_mesh)c->stats.peak_mesh=c->stats.mesh_bytes;
    if(p->mesh){five_mesh_destroy(p->mesh);c->stats.mesh_bytes-=p->bytes;c->stats.swaps++;}
    p->mesh=mesh;p->bytes=cost;p->level=p->requested;
    return 1;
}

static int decode(FiveCity *c,FiveCityPage *p,const void *data,unsigned bytes){
    if(!data)return 0;
    if(p->phase==DIRECTORY){
        if(bytes!=sizeof p->record)return 0;
        memcpy(&p->record,data,bytes);
        if(!valid_record(c,&p->record,p->key))return 0;
        p->phase=p->record.solids.bytes?SOLIDS:ATLAS;
        return 1;
    }
    if(p->phase==SOLIDS){
        if(bytes!=p->record.solids.bytes)return 0;
        memcpy(p->boxes,data,bytes);
        unsigned count=bytes/sizeof(FiveBounds);
        for(unsigned i=0;i<count;i++){
            FiveBounds *b=p->boxes+i;FiveVec3 a=b->min,z=b->max;
            if(!finite3(a)||!finite3(z)||a.x>=z.x||a.y>=z.y||a.z>=z.z||
               a.x<0||a.z<0||z.x>c->desc.size||z.z>c->desc.size||
               a.y<p->record.floor||z.y>p->record.top)return 0;
        }
        p->count=count;p->phase=ATLAS;return 1;
    }
    if(p->phase==ATLAS)return bytes==p->record.atlas.bytes&&open_atlas(c,p,data);
    return bytes==p->record.levels[p->requested].bytes&&install(c,p,data,bytes);
}
static int fits(const FiveCity *c,const FiveCityPage *p){
    if(p->phase==GEOMETRY)
        return aligned(p->record.levels[p->requested].bytes-16)<=c->desc.mesh_budget-c->stats.mesh_bytes;
    if(p->phase==ATLAS)
        return c->stats.atlases<FIVE_CITY_ATLASES&&five_texture_memory(p->record.side,p->record.side)<=c->desc.texture_budget-c->stats.texture_bytes;
    return 1;
}
static void advance(FiveCity *c,FiveCityPage *p,unsigned *uploaded){
    if(p->failed)return;
    if(p->phase==ATLAS&&find_atlas(c,p))return;
    if(p->phase==GEOMETRY){
        if(p->blob&&p->requested!=p->target)cancel(c,p);
        if(p->mesh&&p->level==p->target)return;
    }
    if(!p->blob){
        if(c->stats.pending>=MAX_PENDING)return;
        if(p->phase==DIRECTORY){
            p->blob=five_stream_request(c->desc.file,p->key*sizeof p->record,sizeof p->record);
        }else{
            p->requested=p->target;
            FiveCityRange r=p->phase==SOLIDS?p->record.solids:p->phase==ATLAS?p->record.atlas:p->record.levels[p->requested];
            if(!fits(c,p)){c->stats.blocked++;return;}
            p->blob=five_stream_request_checked(c->desc.file,r.offset,r.bytes,r.crc);
        }
        if(!p->blob)return;
        c->stats.pending++;c->stats.reads++;
    }
    FiveStreamState state=five_stream_state(p->blob);
    if(state==FIVE_STREAM_READING||state==FIVE_STREAM_QUEUED)return;
    if(p->phase>=ATLAS){
        /* Budgets may have changed while the worker was reading. */
        if(state==FIVE_STREAM_READY&&!fits(c,p)){
            c->stats.blocked++;cancel(c,p);return;
        }
        if(*uploaded)return;
        *uploaded=1;
    }
    unsigned bytes=0;
    const void *data=five_stream_data(p->blob,&bytes);
    if(state!=FIVE_STREAM_READY||!decode(c,p,data,bytes)){p->failed=1;c->stats.errors++;}
    cancel(c,p);
}

void five_city_update(FiveCity *c,FiveVec3 focus){
    if(!c||!c->world||five_runtime_drawing())return;
    const FiveCityDesc *d=&c->desc;
    float x=(focus.x-d->origin.x)/d->size,z=(focus.z-d->origin.z)/d->size;
    if(!(x>=0&&z>=0&&x<d->columns&&z<d->rows))return;
    int cx=(int)x,cz=(int)z;
    for(unsigned i=0;i<FIVE_CITY_SLOTS;i++){
        FiveCityPage *p=c->pages+i;
        if(!p->phase)continue;
        int dx=(int)(p->key%d->columns)-cx,dz=(int)(p->key/d->columns)-cz;
        if(dx>3||dx< -3||dz>3||dz< -3)detach(c,p);
    }
    struct Candidate {FiveCityPage *p;float distance;} q[FIVE_CITY_SLOTS];
    unsigned n=0;
    for(int row=cz-3;row<=cz+3;row++)for(int col=cx-3;col<=cx+3;col++){
        if((unsigned)row>=d->rows||(unsigned)col>=d->columns)continue;
        FiveCityPage *p=slot(c,col,row);
        if(!p->phase){p->phase=DIRECTORY;p->key=row*d->columns+col;p->target=2;}
        float dx=fmaxf(0,fabsf(x-col-.5f)-.5f),dz=fmaxf(0,fabsf(z-row-.5f)-.5f);
        float dist=sqrtf(dx*dx+dz*dz)*d->size;
        float limits[]={d->near_distance+(p->target==0?d->hysteresis:0),
                        d->mid_distance+(p->target<=1?d->hysteresis:0)};
        unsigned goal=five_lod_select(dist,limits,3,7);
        if(p->target!=goal&&p->phase==GEOMETRY)p->failed=0;
        p->target=goal;
        unsigned at=n++;
        while(at&&q[at-1].distance>dist){q[at]=q[at-1];at--;}
        q[at]=(struct Candidate){p,dist};
    }
    unsigned uploaded=0;
    FiveCityStats *s=&c->stats;
    s->pages=s->hd=s->lod=s->slod=s->buildings=s->props=s->trees=0;
    for(unsigned i=0;i<n;i++){
        FiveCityPage *p=q[i].p;
        advance(c,p,&uploaded);
        if(!p->mesh)continue;
        s->pages++;s->buildings+=p->record.buildings;s->props+=p->record.props;s->trees+=p->record.trees;
        if(!p->level)s->hd++;else if(p->level==1)s->lod++;else s->slod++;
    }
    latest=*s;
}

/* Sweep each axis against every solid touched by the swept footprint.
 * All limits refer to the feet. A ceiling cannot be selected as a floor. */
static int clip_axis(FiveVec3 pos,float radius,float height,FiveBounds box,unsigned axis,float *delta){
    float center[]={pos.x,pos.y,pos.z};
    float lo[]={box.min.x-radius,box.min.y-height,box.min.z-radius};
    float hi[]={box.max.x+radius,box.max.y,box.max.z+radius};
    for(unsigned k=0;k<3;k++)if(k!=axis&&(center[k]<=lo[k]||center[k]>=hi[k]))return 0;
    float a=center[axis];
    if(*delta>0&&a<=lo[axis]&&a+*delta>=lo[axis]){*delta=lo[axis]-a;return 1;}
    if(*delta<0&&a>=hi[axis]&&a+*delta<=hi[axis]){*delta=hi[axis]-a;return 1;}
    return 0;
}
int five_city_step(FiveCity *c,FiveCharacter *body,FiveVec3 move,float dt,float gravity){
    if(!c||!c->world||!body||!finite3(body->position)||!finite3(move)||!isfinite(body->velocity.y)||
       !(body->radius>0&&body->height>0&&dt>0&&dt<=.25f)||!isfinite(body->height)||!isfinite(gravity))return 0;
    const FiveCityDesc *d=&c->desc;
    FiveCharacter b=*body;
    b.velocity.y+=gravity*dt;move.y+=b.velocity.y*dt;
    if(!isfinite(move.y)||!isfinite(b.velocity.y))return 0;
    float x=b.position.x-d->origin.x,z=b.position.z-d->origin.z,r=b.radius;
    float left=(x+fminf(0,move.x)-r)/d->size,right=(x+fmaxf(0,move.x)+r)/d->size;
    float near_z=(z+fminf(0,move.z)-r)/d->size,far_z=(z+fmaxf(0,move.z)+r)/d->size;
    if(!(left>=0&&near_z>=0&&right<d->columns&&far_z<d->rows&&right-left<7&&far_z-near_z<7))return 0;
    FiveCityPage *pages[FIVE_CITY_SLOTS];unsigned n=0;
    for(unsigned row=(unsigned)near_z;row<=(unsigned)far_z;row++)
        for(unsigned col=(unsigned)left;col<=(unsigned)right;col++){
            FiveCityPage *p=slot(c,col,row);
            if(p->phase<ATLAS||p->key!=row*d->columns+col||n==FIVE_CITY_SLOTS){c->stats.missing++;return 0;}
            pages[n++]=p;
        }
    b.grounded=0;
    const unsigned axes[]={0,2,1};
    for(unsigned k=0;k<3;k++){
        unsigned axis=axes[k];
        float *coord=axis==0?&b.position.x:axis==1?&b.position.y:&b.position.z;
        float delta=axis==0?move.x:axis==1?move.y:move.z;
        if(delta==0)continue;
        float original=delta;
        int hit=0;
        for(unsigned i=0;i<n;i++){
            FiveCityPage *p=pages[i];
            FiveVec3 local={b.position.x-(d->origin.x+(p->key%d->columns)*d->size),
                            b.position.y-d->origin.y,
                            b.position.z-(d->origin.z+(p->key/d->columns)*d->size)};
            FiveBounds base={{0,-1.e20f,0},{d->size,p->record.floor,d->size}};
            hit|=clip_axis(local,r,b.height,base,axis,&delta);
            for(unsigned j=0;j<p->count;j++)hit|=clip_axis(local,r,b.height,p->boxes[j],axis,&delta);
        }
        *coord+=delta;
        if(hit){
            if(axis!=1)c->stats.walls++;
            else{
                if(original<0){c->stats.contacts++;b.grounded=1;}else c->stats.ceilings++;
                b.velocity.y=0;
            }
        }
    }
    if(!finite3(b.position))return 0;
    c->stats.steps++;*body=b;
    return 1;
}
void five_city_rebase(FiveCity *c,FiveVec3 shift){
    if(!c||!c->world||!finite3(shift))return;
    c->desc.origin.x-=shift.x;c->desc.origin.y-=shift.y;c->desc.origin.z-=shift.z;
}
