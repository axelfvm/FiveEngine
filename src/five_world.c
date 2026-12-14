#include "five_systems.h"
#include <math.h>
#include <string.h>
/* Entity: generation in the high 21 bits, slot+1 in the low 11 bits. */
_Static_assert(FIVE_WORLD_CAPACITY>=1&&FIVE_WORLD_CAPACITY<=2047,"world slot must fit 11 bits");
enum {SLOT_BITS=11,SLOT_MASK=(1u<<SLOT_BITS)-1u};
void five_world_init(FiveWorld *w){if(w)memset(w,0,sizeof *w);}
FiveEntity five_world_add(FiveWorld *w,const FiveObject *o){
    if(!w||!o)return 0;
    for(unsigned i=0;i<FIVE_WORLD_CAPACITY;i++)if(!w->objects[i].live){
        unsigned g=w->objects[i].generation%0x1ffffeu+1;
        w->objects[i]=*o;w->objects[i].live=1;w->objects[i].generation=g;
        return (g<<SLOT_BITS)+i+1;
    }
    return 0;
}
FiveObject *five_world_get(FiveWorld *w,FiveEntity e){
    unsigned i=(e&SLOT_MASK)-1u;
    if(!w||i>=FIVE_WORLD_CAPACITY||!w->objects[i].live||w->objects[i].generation!=(e>>SLOT_BITS))return NULL;
    return w->objects+i;
}
int five_world_remove(FiveWorld *w,FiveEntity e){FiveObject *o=five_world_get(w,e);if(!o)return 0;o->live=0;return 1;}
int five_world_set_order(FiveWorld *w,FiveDrawOrder order){
    if(!w||(order!=FIVE_ORDER_DISTANCE&&order!=FIVE_ORDER_STATE))return 0;
    w->order=order;return 1;
}
static int finite3(FiveVec3 v){return isfinite(v.x)&&isfinite(v.y)&&isfinite(v.z);}
/* Counts uses of each mesh reference, then swaps frequently used rigid
 * meshes for their instanced twins. Static tables: presenting thread only. */
unsigned five_world_auto_instance(FiveWorld *w,unsigned min_objects){
    static FiveMesh seen[FIVE_WORLD_CAPACITY*(1+FIVE_LOD_LEVELS)],twins[FIVE_WORLD_CAPACITY*(1+FIVE_LOD_LEVELS)];
    static unsigned uses[FIVE_WORLD_CAPACITY*(1+FIVE_LOD_LEVELS)];
    if(!w||min_objects<2)return 0;
    unsigned unique=0,replaced=0;
    for(unsigned i=0;i<FIVE_WORLD_CAPACITY;i++){
        const FiveObject *o=w->objects+i;if(!o->live||o->pose)continue;
        for(unsigned k=0;k<=FIVE_LOD_LEVELS;k++){
            FiveMesh m=k?o->lod_meshes[k-1]:o->mesh;if(!m)continue;
            unsigned u=0;while(u<unique&&seen[u]!=m)u++;
            if(u==unique){seen[u]=m;uses[u]=0;twins[u]=0;unique++;}
            uses[u]++;
        }
    }
    for(unsigned u=0;u<unique;u++)
        if(uses[u]>=min_objects&&!five_mesh_instances(seen[u]))twins[u]=five_mesh_instanced_twin(seen[u]);
    for(unsigned i=0;i<FIVE_WORLD_CAPACITY;i++){
        FiveObject *o=w->objects+i;if(!o->live||o->pose)continue;
        for(unsigned k=0;k<=FIVE_LOD_LEVELS;k++){
            FiveMesh *m=k?o->lod_meshes+k-1:&o->mesh;if(!*m)continue;
            for(unsigned u=0;u<unique;u++)if(seen[u]==*m){if(twins[u]){*m=twins[u];replaced++;}break;}
        }
    }
    return replaced;
}
unsigned five_world_rebase(FiveWorld *w,FiveVec3 shift){
    if(!w||!finite3(shift))return 0;
    unsigned moved=0;
    for(unsigned i=0;i<FIVE_WORLD_CAPACITY;i++){
        FiveObject *o=w->objects+i;if(!o->live)continue;
        o->transform.m[12]-=shift.x;o->transform.m[13]-=shift.y;o->transform.m[14]-=shift.z;moved++;
    }
    return moved;
}
int five_origin_init(FiveOrigin *o,float threshold,float snap){
    if(!o||!isfinite(threshold)||!isfinite(snap)||snap<=0||threshold<snap*.5f)return 0;
    memset(o,0,sizeof *o);o->threshold=threshold;o->snap=snap;return 1;
}
static float origin_axis(const FiveOrigin *o,float v){
    if(!(fabsf(v)>o->threshold))return 0;
    return o->snap*floorf(v/o->snap+.5f);
}
int five_origin_update(FiveOrigin *o,FiveVec3 focus,FiveVec3 *shift){
    if(shift)*shift=(FiveVec3){0,0,0};
    if(!o||!shift||!(o->snap>0)||!finite3(focus))return 0;
    FiveVec3 s={origin_axis(o,focus.x),origin_axis(o,focus.y),origin_axis(o,focus.z)};
    if(s.x==0&&s.y==0&&s.z==0)return 0;
    o->x+=s.x;o->y+=s.y;o->z+=s.z;*shift=s;return 1;
}
FiveVec3 five_origin_local(const FiveOrigin *o,double x,double y,double z){
    if(!o)return (FiveVec3){(float)x,(float)y,(float)z};
    return (FiveVec3){(float)(x-o->x),(float)(y-o->y),(float)(z-o->z)};
}
void five_origin_absolute(const FiveOrigin *o,FiveVec3 v,double out[3]){
    if(!out)return;
    out[0]=v.x+(o?o->x:0);out[1]=v.y+(o?o->y:0);out[2]=v.z+(o?o->z:0);
}
int five_bounds_visible(FiveBounds b,const FiveMat4 *m){
    if(!m)return 0;
    for(unsigned plane=0;plane<6;plane++){
        unsigned axis=plane/2;float sign=plane&1?-1.f:1.f,p[4];
        for(unsigned k=0;k<4;k++)p[k]=m->m[k*4+3]+sign*m->m[k*4+axis];
        float x=p[0]>=0?b.max.x:b.min.x,y=p[1]>=0?b.max.y:b.min.y,z=p[2]>=0?b.max.z:b.min.z;
        if(p[0]*x+p[1]*y+p[2]*z+p[3]<0)return 0;
    }return 1;
}
unsigned five_lod_select(float distance,const float *thresholds,unsigned n,unsigned resident){
    if(!thresholds||!n||n>32||!isfinite(distance)||distance<0)return n;
    unsigned selected=0;while(selected+1<n&&distance>=thresholds[selected])selected++;
    for(unsigned i=selected;i<n;i++)if(resident&(1u<<i))return i;
    for(unsigned i=selected;i>0;i--)if(resident&(1u<<(i-1)))return i-1;
    return n;
}
#include "internal/visibility.h"
/* A convex opaque box hides the whole target if every target corner
 * intersects its interior before reaching the target, beyond the near plane.
 * Shrink the occluder and skip ambiguous or intersecting cases. */
static int hidden(const FiveDrawList *l,const FiveObject *o){
    if(!l->blocker_count||(l->vp.m[3]==0&&l->vp.m[7]==0&&l->vp.m[11]==0))return 0;
    const float *m=o->transform.m,*v=l->vp.m;
    FiveBounds a=o->bounds;
    float eye[3]={l->eye.x,l->eye.y,l->eye.z};
    float points[8][3];
    for(unsigned j=0;j<8;j++){
        float x=j&1?a.max.x:a.min.x,y=j&2?a.max.y:a.min.y,z=j&4?a.max.z:a.min.z;
        for(unsigned k=0;k<3;k++)points[j][k]=m[k]*x+m[k+4]*y+m[k+8]*z+m[k+12];
    }
    for(unsigned i=0;i<l->blocker_count;i++){
        FiveBounds b=l->blockers[i];
        float lo[]={b.min.x+.002f,b.min.y+.002f,b.min.z+.002f};
        float hi[]={b.max.x-.002f,b.max.y-.002f,b.max.z-.002f};
        unsigned j=0;
        for(;j<8;j++){
            float near=0,far=.99999f;
            for(unsigned k=0;k<3;k++){
                float d=points[j][k]-eye[k];
                if(!(lo[k]<hi[k])||!isfinite(d)){far=-1;break;}
                if(fabsf(d)<1e-8f){
                    if(eye[k]<=lo[k]||eye[k]>=hi[k]){far=-1;break;}
                    continue;
                }
                float u=(lo[k]-eye[k])/d,w=(hi[k]-eye[k])/d;
                near=fmaxf(near,fminf(u,w));far=fminf(far,fmaxf(u,w));
                if(near>=far)break;
            }
            if(near<=0||near>=far)break;
            float clip=v[14]+v[15];
            for(unsigned k=0;k<3;k++)
                clip+=(v[4*k+2]+v[4*k+3])*(eye[k]+near*(points[j][k]-eye[k]));
            if(!(clip>.001f))break;
        }
        if(j==8)return 1;
    }
    return 0;
}
/* Total order used by every draw list: opaque before transparent; opaque
 * near-first (optionally grouped by state), transparent far-first, then slot. */
static int before(const FiveWorld *w,unsigned a,float da,FiveMesh ma,unsigned b,float db,FiveMesh mb){
    const FiveObject *x=w->objects+a,*y=w->objects+b;
    int tx=x->transparent!=0,ty=y->transparent!=0;
    if(tx!=ty)return tx<ty;
    if(!tx&&w->order==FIVE_ORDER_STATE){
        if(x->material!=y->material)return x->material<y->material;
        if(ma!=mb)return ma<mb;
    }
    if(da!=db)return tx?da>db:da<db;
    return a<b;
}
static int entry_before(const FiveDrawList *l,unsigned i,unsigned j){
    return before(l->world,l->order[i],l->distance[i],l->meshes[i],l->order[j],l->distance[j],l->meshes[j]);
}
static void swap_entries(FiveDrawList *l,unsigned i,unsigned j){
    unsigned o=l->order[i];float d=l->distance[i];FiveMesh m=l->meshes[i];
    l->order[i]=l->order[j];l->distance[i]=l->distance[j];l->meshes[i]=l->meshes[j];
    l->order[j]=o;l->distance[j]=d;l->meshes[j]=m;
}
static void sift(FiveDrawList *l,unsigned root,unsigned n){
    for(;;){
        unsigned child=2*root+1;if(child>=n)return;
        if(child+1<n&&entry_before(l,child,child+1))child++;
        if(!entry_before(l,root,child))return;
        swap_entries(l,root,child);root=child;
    }
}
/* In-place heapsort: O(n log n), no scratch storage, deterministic order. */
static void sort_list(FiveDrawList *l){
    unsigned n=l->count;
    for(unsigned i=n/2;i>0;i--)sift(l,i-1,n);
    while(n>1){n--;swap_entries(l,0,n);sift(l,0,n);}
}
/* Mesh for squared distance d: the last LOD whose range has been reached. */
static FiveMesh lod_mesh(const FiveObject *o,float d){
    FiveMesh mesh=o->mesh;
    for(unsigned k=0;k<FIVE_LOD_LEVELS;k++){
        float r=o->lod_ranges[k];
        if(!o->lod_meshes[k]||!(r>0)||d<r*r)break;
        mesh=o->lod_meshes[k];
    }
    return mesh;
}
/* World-space frustum planes, normalized for sphere tests. A zero normal
 * disables the fast path for that list. */
typedef struct {float p[6][4];int usable;} Planes;
static void planes_from(const FiveMat4 *m,Planes *f){
    f->usable=1;
    for(unsigned plane=0;plane<6;plane++){
        unsigned axis=plane/2;float sign=plane&1?-1.f:1.f,*p=f->p[plane];
        for(unsigned k=0;k<4;k++)p[k]=m->m[k*4+3]+sign*m->m[k*4+axis];
        float len=sqrtf(p[0]*p[0]+p[1]*p[1]+p[2]*p[2]);
        if(!(len>1e-20f)||!isfinite(len)){f->usable=0;return;}
        for(unsigned k=0;k<4;k++)p[k]/=len;
    }
}
/* -1 outside, 1 inside, 0 needs the exact box test. */
static int sphere_class(const Planes *f,const FiveObject *o){
    if(!f->usable)return 0;
    const float *m=o->transform.m;
    float cx=(o->bounds.min.x+o->bounds.max.x)*.5f,cy=(o->bounds.min.y+o->bounds.max.y)*.5f,cz=(o->bounds.min.z+o->bounds.max.z)*.5f;
    float ex=(o->bounds.max.x-o->bounds.min.x)*.5f,ey=(o->bounds.max.y-o->bounds.min.y)*.5f,ez=(o->bounds.max.z-o->bounds.min.z)*.5f;
    float w[3];for(unsigned k=0;k<3;k++)w[k]=m[k]*cx+m[k+4]*cy+m[k+8]*cz+m[k+12];
    float r=fabsf(ex)*sqrtf(m[0]*m[0]+m[1]*m[1]+m[2]*m[2])+fabsf(ey)*sqrtf(m[4]*m[4]+m[5]*m[5]+m[6]*m[6])+
            fabsf(ez)*sqrtf(m[8]*m[8]+m[9]*m[9]+m[10]*m[10]);
    if(!isfinite(r)||m[3]!=0||m[7]!=0||m[11]!=0||m[15]!=1)return 0;
    int inside=1;
    for(unsigned i=0;i<6;i++){
        const float *p=f->p[i];float d=p[0]*w[0]+p[1]*w[1]+p[2]*w[2]+p[3];
        if(d< -r)return -1;
        if(!(d>=r))inside=0;
    }
    return inside;
}
void five_draw_partition(FiveDrawList *l,unsigned first,unsigned step){
    l->count=l->occluded=0;
    Planes frustum;planes_from(&l->vp,&frustum);
    for(unsigned i=first;i<FIVE_WORLD_CAPACITY;i+=step){
        const FiveObject *o=l->world->objects+i;
        if(!o->live||!o->mesh)continue;
        float dx=o->transform.m[12]-l->eye.x,dy=o->transform.m[13]-l->eye.y,dz=o->transform.m[14]-l->eye.z;
        float d=dx*dx+dy*dy+dz*dz;
        if(o->lod_distance>0&&d>o->lod_distance*o->lod_distance)continue;
        int c=sphere_class(&frustum,o);
        if(c<0)continue;
        if(!c){FiveMat4 clip=five_multiply(l->vp,o->transform);if(!five_bounds_visible(o->bounds,&clip))continue;}
        if(hidden(l,o)){l->occluded++;continue;}
        l->order[l->count]=i;l->distance[l->count]=d;l->meshes[l->count]=lod_mesh(o,d);l->count++;
    }
    sort_list(l);
}
/* Both lists are sorted and cover disjoint slots: merge from the back. */
void five_draw_merge(FiveDrawList *a,const FiveDrawList *b){
    unsigned nb=b->count;if(nb>FIVE_WORLD_CAPACITY-a->count)nb=FIVE_WORLD_CAPACITY-a->count;
    unsigned i=a->count,j=nb,k=a->count+nb;
    while(j){
        if(i&&before(a->world,b->order[j-1],b->distance[j-1],b->meshes[j-1],a->order[i-1],a->distance[i-1],a->meshes[i-1])){
            k--;i--;a->order[k]=a->order[i];a->distance[k]=a->distance[i];a->meshes[k]=a->meshes[i];
        }else{k--;j--;a->order[k]=b->order[j];a->distance[k]=b->distance[j];a->meshes[k]=b->meshes[j];}
    }
    a->count+=nb;a->occluded+=b->occluded;
}
int five_draw_prepare(FiveDrawList *l,const FiveWorld *w,const FiveMat4 *vp,FiveVec3 eye,
                      const FiveBounds *blocks,unsigned count){
    if(!l||!w||!vp||(count&&!blocks)||count>FIVE_WORLD_CAPACITY)return 0;
    l->world=w;l->vp=*vp;l->eye=eye;l->blockers=blocks;l->blocker_count=count;
    five_draw_partition(l,0,1);return 1;
}
/* Instanced meshes: opaque objects sharing mesh and material are gathered
 * from the whole opaque part of the list (their order only affects cost), in
 * batches of up to the mesh's replica count. Transparent objects only merge
 * with consecutive neighbours, so far-first blending order is kept. */
static int batchable(const FiveObject *o,FiveMesh mesh){return !o->pose&&five_mesh_instances(mesh)!=0;}
static void to_bone(const FiveMat4 *m,FiveBone *b){
    for(unsigned r=0;r<3;r++)for(unsigned c=0;c<4;c++)b->m[r*4+c]=m->m[c*4+r];
}
void five_draw_submit(const FiveDrawList *l){
    if(!l||!l->world)return;
    FiveBone batch[FIVE_INSTANCE_MAX];
    unsigned char used[(FIVE_WORLD_CAPACITY+7)/8]={0};
    five_render_prepare_list(l);
    for(unsigned i=0;i<l->count;i++){
        if(used[i/8]&(1u<<(i%8)))continue;
        const FiveObject *o=l->world->objects+l->order[i];FiveMesh mesh=l->meshes[i];
        if(!batchable(o,mesh)){
            if(five_render_draw_prepared(l,i))continue;
            if(o->pose)five_skin_mesh_draw(mesh,o->material,&o->transform,&l->vp,o->pose,o->bone_count);
            else five_surface_draw(mesh,o->material,&o->transform,&l->vp);
            continue;
        }
        unsigned copies=five_mesh_instances(mesh);if(copies>FIVE_INSTANCE_MAX)copies=FIVE_INSTANCE_MAX;
        unsigned n=0;
        for(unsigned j=i;j<l->count&&n<copies;j++){
            if(used[j/8]&(1u<<(j%8)))continue;
            const FiveObject *x=l->world->objects+l->order[j];
            int same=l->meshes[j]==mesh&&batchable(x,mesh)&&x->material==o->material&&(x->transparent!=0)==(o->transparent!=0);
            if(!same){if(o->transparent)break;continue;}
            used[j/8]|=(unsigned char)(1u<<(j%8));to_bone(&x->transform,batch+n);n++;
        }
        five_instanced_draw(mesh,o->material,&l->vp,batch,n);
    }
    five_render_list_end();
}
void five_world_draw(FiveWorld *w,const FiveMat4 *vp,FiveVec3 eye){
    FiveDrawList list;
    if(five_draw_prepare(&list,w,vp,eye,NULL,0))five_draw_submit(&list);
}
static int overlap(FiveBounds a,FiveBounds b){return a.min.x<b.max.x&&a.max.x>b.min.x&&a.min.y<b.max.y&&a.max.y>b.min.y&&a.min.z<b.max.z&&a.max.z>b.min.z;}
static FiveBounds character_box(const FiveCharacter *b){return (FiveBounds){{b->position.x-b->radius,b->position.y,b->position.z-b->radius},{b->position.x+b->radius,b->position.y+b->height,b->position.z+b->radius}};}
int five_character_step(FiveCharacter *b,const FiveBounds *obstacles,unsigned n,FiveVec3 move,float dt,float gravity){
    if(!b||(!obstacles&&n)||!isfinite(dt)||dt<=0||dt>.25f||!isfinite(gravity)||!isfinite(b->radius)||!isfinite(b->height)||b->radius<=0||b->height<=0)return 0;
    if(!isfinite(b->position.x)||!isfinite(b->position.y)||!isfinite(b->position.z)||!isfinite(b->velocity.y))return 0;
    if(!isfinite(move.x)||!isfinite(move.y)||!isfinite(move.z))return 0;
    float velocity=b->velocity.y+gravity*dt;move.y+=velocity*dt;
    float required=1+ceilf(fmaxf(fabsf(move.x),fmaxf(fabsf(move.y),fabsf(move.z)))/fmaxf(.01f,b->radius*.5f));
    if(!isfinite(velocity)||!isfinite(required)||required>256)return 0;
    unsigned steps=(unsigned)required;b->velocity.y=velocity;
    b->grounded=0;float v[3]={move.x/steps,move.y/steps,move.z/steps};
    for(unsigned s=0;s<steps;s++)for(unsigned axis=0;axis<3;axis++){
        float *p=axis==0?&b->position.x:axis==1?&b->position.y:&b->position.z;float old=*p;*p+=v[axis];
        FiveBounds box=character_box(b);for(unsigned i=0;i<n;i++)if(overlap(box,obstacles[i])){*p=old;if(axis==1){if(v[axis]<0)b->grounded=1;b->velocity.y=0;}break;}
    }return 1;
}
unsigned five_particles_step(FiveParticle *p,unsigned n,float dt,FiveVec3 acceleration){
    if(!p||!isfinite(dt)||dt<0)return n;
    unsigned live=0;for(unsigned i=0;i<n;i++){
        FiveParticle a=p[i];a.life-=dt;if(a.life<=0)continue;
        a.velocity.x+=acceleration.x*dt;a.velocity.y+=acceleration.y*dt;a.velocity.z+=acceleration.z*dt;
        a.position.x+=a.velocity.x*dt;a.position.y+=a.velocity.y*dt;a.position.z+=a.velocity.z*dt;p[live++]=a;
    }return live;
}
int five_clip_sample(const FiveBone *frames,unsigned n,unsigned bones,float seconds,float fps,int loop,FiveBone *pose){
    if(!frames||!pose||!n||!bones||n>1000000/bones||!isfinite(seconds)||!isfinite(fps)||seconds<0||fps<=0)return 0;
    float t=seconds*fps;if(!isfinite(t))return 0;if(loop)t=fmodf(t,(float)n);else t=fminf(t,n-1.f);
    unsigned a=(unsigned)t,b=a+1;if(b==n)b=loop?0:a;return five_pose_blend(frames+a*bones,frames+b*bones,bones,t-a,pose);
}
