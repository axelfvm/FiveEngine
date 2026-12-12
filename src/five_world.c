#include "five_systems.h"
#include <math.h>
#include <string.h>
void five_world_init(FiveWorld *w){if(w)memset(w,0,sizeof *w);}
FiveEntity five_world_add(FiveWorld *w,const FiveObject *o){
    if(!w||!o)return 0;
    for(unsigned i=0;i<FIVE_WORLD_CAPACITY;i++)if(!w->objects[i].live){unsigned g=w->objects[i].generation%0x7ffffeu+1;w->objects[i]=*o;w->objects[i].live=1;w->objects[i].generation=g;return g*512+i+1;}return 0;
}
FiveObject *five_world_get(FiveWorld *w,FiveEntity e){unsigned i=(e&511u)-1;if(!w||i>=FIVE_WORLD_CAPACITY||!w->objects[i].live||w->objects[i].generation!=(e>>9))return NULL;return w->objects+i;}
int five_world_remove(FiveWorld *w,FiveEntity e){FiveObject *o=five_world_get(w,e);if(!o)return 0;o->live=0;return 1;}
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
    for(unsigned i=selected;i>0;i--)if(resident&(1u<<(i-1)))return i-1;return n;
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
static void insert_draw(FiveDrawList *l,unsigned i,float d){
    const FiveObject *o=l->world->objects+i;
    unsigned at=l->count++;
    while(at){
        unsigned id=l->order[at-1];
        const FiveObject *prev=l->world->objects+id;
        float pd=l->distance[at-1];
        int move=(prev->transparent!=0)>(o->transparent!=0)||
            ((prev->transparent!=0)==(o->transparent!=0)&&
             (pd==d?id>i:(o->transparent?pd<d:pd>d)));
        if(!move)break;
        l->order[at]=id;l->distance[at]=pd;at--;
    }
    l->order[at]=i;l->distance[at]=d;
}
void five_draw_partition(FiveDrawList *l,unsigned first,unsigned step){
    l->count=l->occluded=0;
    for(unsigned i=first;i<FIVE_WORLD_CAPACITY;i+=step){
        const FiveObject *o=l->world->objects+i;
        if(!o->live||!o->mesh)continue;
        float dx=o->transform.m[12]-l->eye.x,dy=o->transform.m[13]-l->eye.y,dz=o->transform.m[14]-l->eye.z;
        float d=dx*dx+dy*dy+dz*dz;
        if(o->lod_distance>0&&d>o->lod_distance*o->lod_distance)continue;
        FiveMat4 clip=five_multiply(l->vp,o->transform);
        if(!five_bounds_visible(o->bounds,&clip))continue;
        if(hidden(l,o)){l->occluded++;continue;}
        insert_draw(l,i,d);
    }
}
void five_draw_merge(FiveDrawList *a,const FiveDrawList *b){
    for(unsigned i=0;i<b->count;i++)insert_draw(a,b->order[i],b->distance[i]);
    a->occluded+=b->occluded;
}
int five_draw_prepare(FiveDrawList *l,const FiveWorld *w,const FiveMat4 *vp,FiveVec3 eye,
                      const FiveBounds *blocks,unsigned count){
    if(!l||!w||!vp||(count&&!blocks)||count>FIVE_WORLD_CAPACITY)return 0;
    l->world=w;l->vp=*vp;l->eye=eye;l->blockers=blocks;l->blocker_count=count;
    five_draw_partition(l,0,1);return 1;
}
void five_draw_submit(const FiveDrawList *l){
    if(!l||!l->world)return;
    for(unsigned i=0;i<l->count;i++){
        const FiveObject *o=l->world->objects+l->order[i];
        if(o->pose)five_skin_mesh_draw(o->mesh,o->material,&o->transform,&l->vp,o->pose,o->bone_count);
        else five_surface_draw(o->mesh,o->material,&o->transform,&l->vp);
    }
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
