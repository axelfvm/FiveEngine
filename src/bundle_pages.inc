/* Typed F5X1 arrays. Zero denotes a missing child, never a valid field. */
static unsigned item(const Doc *b,unsigned a,unsigned n){
    if(!a||*ptr(b,a)!='[')return 0;
    for(unsigned j=a+1;j<b->tokens[a].next;j=b->tokens[j].next)if(!n--)return j;
    return 0;
}
static unsigned group(const Doc *b,unsigned a,const char *type){
    unsigned v=item(b,a,1);
    return eq(b,item(b,a,0),type)&&v&&*ptr(b,v)=='['&&!item(b,a,2)?v:0;
}
static unsigned fields(const Doc *b,unsigned a,const char *name,unsigned count){
    unsigned v=item(b,a,2);
    return eq(b,item(b,a,0),"record")&&eq(b,item(b,a,1),name)&&!item(b,a,3)&&
           item(b,v,count-1)&&!item(b,v,count)?v:0;
}
#define FOR_CHILD(b,a,j) for(unsigned j=(a)+1;(a)&&j<(b)->tokens[a].next;j=(b)->tokens[j].next)
static unsigned lookup(const Doc *b,unsigned map,const char *key,unsigned cell){
    unsigned pairs=group(b,map,"map"),result=0;
    FOR_CHILD(b,pairs,i){
        unsigned k=item(b,i,0),v=item(b,i,1),num;
        if(!k||!v||item(b,i,2))return 0;
        if(key?eq(b,k,key):(number(b,k,&num)&&num==cell)){
            if(result)return 0;
            result=v;
        }
    }
    return result;
}
/* Gather any number of content-addressed chunks into caller-owned storage. */
static int gather(const FiveBundleComponent *c,unsigned encoded,void *dst,unsigned max,unsigned *size){
    const Doc *b=&c->footer;
    unsigned chunks=group(b,encoded,"bytes"),used=0;
    if(!chunks)return 0;
    FOR_CHILD(b,chunks,i){
        char key[65];unsigned start,n;
        if(!hash(b,i)||!string(b,i,key,sizeof key))return 0;
        unsigned pair=get(b,1,key);
        if(!pair||!number(b,pair+1,&start)||!number(b,pair+2,&n)||n>max-used)return 0;
        const unsigned char *raw=range_bytes(c,start,n,0,i);
        if(!raw)return 0;
        if(dst)memcpy((unsigned char *)dst+used,raw,n);
        used+=n;
    }
    *size=used;return 1;
}
/* Borrow a contiguous array when possible. Split arrays are rejected rather
 * than treating unrelated deduplicated bytes as adjacent memory. */
static const unsigned char *array_data(const FiveBundleComponent *c,unsigned a,const char *dtype,
                                       unsigned corners,unsigned width,unsigned *rows){
    const Doc *b=&c->footer;
    unsigned shape=item(b,a,2),n,w,dim=1+(corners!=0)+(width!=0);
    if(!eq(b,item(b,a,0),"array")||!eq(b,item(b,a,1),dtype)||item(b,a,4)||
       !number(b,item(b,shape,0),&n)||item(b,shape,dim)||
       (corners&&(!number(b,item(b,shape,1),&w)||w!=corners))||
       (width&&(!number(b,item(b,shape,dim-1),&w)||w!=width)))return NULL;
    unsigned stride=4*(corners?corners:1)*(width?width:1);
    unsigned chunks=group(b,item(b,a,3),"bytes"),used=0,base=0;
    if(!chunks||n>0x7fffffffu/stride)return NULL;
    FOR_CHILD(b,chunks,i){
        char key[65];unsigned start,size;
        if(!hash(b,i)||!string(b,i,key,sizeof key))return NULL;
        unsigned pair=get(b,1,key);
        if(!pair||!number(b,pair+1,&start)||!number(b,pair+2,&size)||size>n*stride-used)return NULL;
        if(!used)base=start;
        if(start!=base+used)return NULL;
        used+=size;
    }
    if(used!=n*stride)return NULL;
    *rows=n;return range_bytes(c,base,used,chunks,0);
}
static unsigned word(const unsigned char *p){uint32_t u;memcpy(&u,p,4);return u;}
static int vector(const unsigned char *p,FiveVec3 *v){
    memcpy(v,p,12);return isfinite(v->x)&&isfinite(v->y)&&isfinite(v->z);
}
static unsigned cell_map(const FiveBundleComponent *c,unsigned scene,unsigned cell,unsigned collision){
    if(c->owner&&c->owner->grid.index){
        const FiveBundleGrid *g=&c->owner->grid;
        if(cell>=g->columns*g->rows)return 0;
        return collision?g->index[cell].collision:g->index[cell].packets;
    }
    return lookup(&c->footer,scene?item(&c->footer,scene,collision):c->root,NULL,cell);
}
int five_bundle_collision(const FiveBundleComponent *c,unsigned cell,FiveBundleCollision *out){
    if(!out)return 0;
    out->count=out->box_count=0;
    if(!c||!c->root)return 0;
    const Doc *b=&c->footer;
    unsigned scene=fields(b,c->root,"Prepared",4);
    unsigned page=fields(b,cell_map(c,scene,cell,1),"Page",5);
    unsigned faces=group(b,item(b,page,3),"tuple"),np,nt,no,bytes;
    if(!page||!faces||out->box_capacity>UINT32_MAX/24||
       !gather(c,item(b,page,0),out->boxes,out->box_capacity*24,&bytes)||
       bytes%24||(bytes&&!out->boxes))return 0;
    for(unsigned i=0;i<bytes/24;i++){
        FiveBounds box=out->boxes[i];
        FiveVec3 l=box.min,h=box.max;
        if(!isfinite(l.x)||!isfinite(l.y)||!isfinite(l.z)||!isfinite(h.x)||!isfinite(h.y)||
           !isfinite(h.z)||l.x>h.x||l.y>h.y||l.z>h.z)return 0;
    }
    const unsigned char *pos=array_data(c,item(b,page,1),"<f4",0,3,&np);
    const unsigned char *ix=array_data(c,item(b,page,2),"<u4",0,3,&nt);
    const unsigned char *origin=array_data(c,item(b,page,4),"<u4",0,0,&no);
    if(!pos||!ix||!origin||nt!=no||nt>out->capacity||(nt&&!out->triangles))return 0;
    unsigned cursor=faces+1,index=0;
    for(unsigned i=0;i<nt;i++){
        FiveBundleTriangle *t=out->triangles+i;
        t->face=word(origin+4*i);
        if(t->face<index){cursor=faces+1;index=0;}
        while(index<t->face&&cursor<b->tokens[faces].next){cursor=b->tokens[cursor].next;index++;}
        if(cursor>=b->tokens[faces].next||
           !number(b,item(b,fields(b,cursor,"Face",8),3),&t->material))return 0;
        for(unsigned j=0;j<3;j++){
            unsigned v=word(ix+12*i+4*j);
            if(v>=np||!vector(pos+12*v,&t->p[j]))return 0;
        }
    }
    out->count=nt;out->box_count=bytes/24;return 1;
}
int five_bundle_support(const FiveBundleCollision *page,float x,float z,float ceiling,
                        float *height,unsigned *face,unsigned *material){
    if(!page||!page->triangles||page->count>page->capacity||!height||!face||!material||
       !isfinite(x)||!isfinite(z)||!isfinite(ceiling))return 0;
    const FiveBundleTriangle *hit=NULL;
    double best=0;
    for(unsigned i=0;i<page->count;i++){
        const FiveBundleTriangle *t=page->triangles+i;
        FiveVec3 a=t->p[0],b=t->p[1],c=t->p[2];
        double dx=(double)x-a.x,dz=(double)z-a.z,bx=(double)b.x-a.x,bz=(double)b.z-a.z;
        double cx=(double)c.x-a.x,cz=(double)c.z-a.z,det=bx*cz-bz*cx;
        if(fabs(det)<1e-12)continue;
        double u=(dx*cz-dz*cx)/det,v=(dz*bx-dx*bz)/det;
        if(u< -1e-7||v< -1e-7||u+v>1.0000001)continue;
        double y=a.y+u*((double)b.y-a.y)+v*((double)c.y-a.y);
        if(y<=ceiling+1e-6&&(!hit||y>best||(y==best&&t->face>hit->face))){hit=t;best=y;}
    }
    if(!hit)return 0;
    *height=(float)best;*face=hit->face;*material=hit->material;return 1;
}

#include "internal/platform.h"

static unsigned surface_packet(const FiveBundleComponent *c,unsigned scene,unsigned cell,unsigned tier,unsigned packet){
    const Doc *b=&c->footer;
    unsigned groups=group(b,cell_map(c,scene,cell,0),"map");
    FOR_CHILD(b,groups,i){
        unsigned key=group(b,item(b,i,0),"tuple"),level,bucket;
        if(!number(b,item(b,key,0),&level)||level!=tier||!number(b,item(b,key,1),&bucket)||
           bucket||!eq(b,item(b,key,2),"surface"))continue;
        unsigned list=group(b,item(b,i,1),"list");
        return fields(b,item(b,list,packet),"Packet",5);
    }
    return 0;
}
#include "bundle_dds.inc"
static int diffuse(const FiveBundleComponent *c,unsigned scene,unsigned tier,unsigned mat,const FiveBundleWorkspace *w,
                   FiveBundleSurface *surface){
    const Doc *b=&c->footer;
    unsigned mask,bucket,bindings=group(b,item(b,mat,5),"tuple");
    unsigned vectors=group(b,item(b,mat,6),"tuple"),issues=group(b,item(b,mat,8),"tuple");
    if(!eq(b,item(b,mat,0),"surface")||!number(b,item(b,mat,3),&bucket)||bucket||
       !number(b,item(b,mat,4),&mask)||!mask||!bindings||item(b,bindings,1)||
       !vectors||item(b,vectors,0)||!issues||item(b,issues,0))return 0;
    unsigned binding=fields(b,item(b,bindings,0),"Binding",5),id=item(b,binding,4);
    char key[65];
    if(!eq(b,item(b,binding,1),"color")||!hash(b,id)||!string(b,id,key,sizeof key))return 0;
    unsigned texture=lookup(b,item(b,scene,2),key,0);
    FiveBundleStream *owner=c->owner;
    if(!texture)return 0;
    unsigned levels=group(b,lookup(b,texture,"levels",0),"list"),mip=0;
    while(mip<tier&&item(b,levels,mip+1))mip++;
    unsigned level=item(b,levels,mip),token=level?level:texture;
    if(owner)for(unsigned i=0;i<FIVE_BUNDLE_TEXTURES;i++){
        FiveBundleTexture *cached=owner->textures+i;
        if(cached->handle&&cached->token==token){
            cached->refs++;cached->stamp=++owner->stamp;owner->texture_hits++;
            surface->shared=cached;surface->texture=cached->handle;
            return 1;
        }
    }
    /* End of the following level records of at least 16 px, for BC chains. */
    unsigned gather_to=0;
    for(unsigned next=mip+1;item(b,levels,next);next++){
        unsigned f=fields(b,item(b,levels,next),"Level",4),lw=0,lh=0,lf=0,lt=0;
        if(!f||!number(b,item(b,f,0),&lw)||!number(b,item(b,f,1),&lh)||!number(b,item(b,f,2),&lf)||
           !number(b,item(b,f,3),&lt)||lw<16||lh<16)break;
        gather_to=lt;
    }
    unsigned x=0,h=0,native=0,chain=1;
    if(!decode_dds(c,texture,level,mip,id,w,&x,&h,&native,gather_to,&chain))return 0;
    unsigned bytes=five_texture_memory(x,h);
    unsigned compressed=0;
    for(unsigned l=0;l<chain;l++)compressed+=((x>>l)/4)*((h>>l)/4)*(native==1?8:16);
    if(native)bytes=((compressed+4095u)&~4095u);
    FiveBundleTexture *slot=owner?texture_slot(owner,bytes):NULL;
    if(owner&&!slot)return 0;
    surface->texture=native?five_texture_bc_levels(x,h,native,w->pixels,compressed,chain):five_texture_rgba(x,h,w->pixels);
    if(native&&surface->texture)owner->compressed_uploads++;
    if(!surface->texture)return 0;
    if(slot){
        *slot=(FiveBundleTexture){surface->texture,token,1,bytes,++owner->stamp};
        owner->texture_bytes+=bytes;owner->texture_uploads++;surface->shared=slot;
    }
    return 1;
}
void five_bundle_surface_release(FiveBundleSurface *s){
    if(!s||five_runtime_drawing())return;
    if(s->mesh)five_mesh_destroy(s->mesh);
    if(s->material)five_material_destroy(s->material);
    if(s->shared)s->shared->refs--;
    else if(s->texture)five_texture_destroy(s->texture);
    *s=(FiveBundleSurface){0};
}
int five_bundle_surface(const FiveBundleComponent *c,unsigned cell,unsigned tier,unsigned packet,
                        const FiveBundleWorkspace *w,FiveBundleSurface *out){
    if(!c||!c->root||!w||!w->vertices||!w->indices||!w->pixels||tier>2||
       !out||out->mesh||out->texture||out->material||five_runtime_drawing())return 0;
    const Doc *b=&c->footer;
    unsigned scene=fields(b,c->root,"Prepared",4),p=surface_packet(c,scene,cell,tier,packet),level;
    if(!p||!number(b,item(b,p,1),&level)||level!=tier)return 0;
    unsigned channels=item(b,p,4),n,m,k;
    const unsigned char *xyz=array_data(c,lookup(b,channels,"Position",0),"<f4",3,3,&n);
    const unsigned char *normal=array_data(c,lookup(b,channels,"Normal",0),"<f4",3,3,&m);
    const unsigned char *uv=array_data(c,lookup(b,channels,"TexCoord0",0),"<f4",3,2,&k);
    if(!xyz||!normal||!uv||!n||m!=n||k!=n||n>21845||3*n>w->capacity)return 0;
    unsigned color=lookup(b,channels,"Colour0",0);
    if(color){
        const unsigned char *rgba=array_data(c,color,"<f4",3,4,&m);
        if(!rgba||m!=n)return 0;
        for(unsigned i=0;i<12*n;i++){
            float value;memcpy(&value,rgba+4*i,4);
            if(value!=255)return 0;
        }
    }
    for(unsigned i=0;i<n*3;i++){
        FiveVec3 v,d;float t[2];
        memcpy(t,uv+8*i,8);
        if(!vector(xyz+12*i,&v)||!vector(normal+12*i,&d)||!isfinite(t[0])||!isfinite(t[1]))return 0;
        w->vertices[i]=(FiveSurfaceVertex){v.x,v.y,v.z,d.x,d.y,d.z,t[0],t[1]};
        w->indices[i]=(uint16_t)i;
    }
    FiveBundleSurface s={0};
    FiveSurfaceVertex a=w->vertices[0];
    s.bounds.min=s.bounds.max=(FiveVec3){a.x,a.y,a.z};
    for(unsigned i=1;i<n*3;i++){
        FiveSurfaceVertex v=w->vertices[i];
        FiveVec3 lo=s.bounds.min,hi=s.bounds.max;
        s.bounds.min=(FiveVec3){fminf(lo.x,v.x),fminf(lo.y,v.y),fminf(lo.z,v.z)};
        s.bounds.max=(FiveVec3){fmaxf(hi.x,v.x),fmaxf(hi.y,v.y),fmaxf(hi.z,v.z)};
    }
    if(!diffuse(c,scene,tier,fields(b,item(b,p,3),"Material",9),w,&s))return 0;
    if(s.texture)s.material=five_material_create(&(FiveMaterialDesc){.texture=s.texture,.tint={1,1,1,1}});
    if(s.material)s.mesh=(c->owner&&c->owner->grid.compact_vertices?five_surface_compact:five_surface_create)(w->vertices,n*3,w->indices,n*3);
    if(!s.mesh){five_bundle_surface_release(&s);return 0;}
    *out=s;return 1;
}
