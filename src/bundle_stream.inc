/* One staging set for the entire window. The world sees only complete tiers. */
static FiveVec3 cell_origin(const FiveBundleGrid *g,unsigned key){
    FiveVec3 o=g->origin;
    o.x+=(key%g->columns)*g->size;
    o.z+=(key/g->columns)*g->size;
    return o;
}
static void forget_prediction(FiveBundleStream *s,int discard){
    while(s->predicted_count){
        FiveBlob h=s->predicted[--s->predicted_count];
        if(discard&&five_stream_state(h)!=FIVE_STREAM_READY)five_stream_discard(h);
        else five_stream_release(h);
    }
    s->predicted_cell=0;
}
static void unstage(FiveBundleStream *s){
    if(s->pending)s->cancelled++;
    release_ranges(s);
    while(s->built)five_bundle_surface_release(&s->staged[--s->built]);
    s->building=0;
}
static void evict_cell(FiveBundleStream *s,FiveBundleSlot *p){
    if(!p->live)return;
    if(s->building==(unsigned)(p-s->slots)+1)unstage(s);
    for(unsigned i=0;i<p->count;i++){
        five_world_remove(s->world,p->entities[i]);
        five_bundle_surface_release(p->surfaces+i);
    }
    if(p->count||p->collision.count||p->collision.box_count)s->evictions++;
    *p=(FiveBundleSlot){0};
}
void five_bundle_stream_shutdown(FiveBundleStream *s){
    if(!s||!s->world||five_runtime_drawing())return;
    forget_prediction(s,1);
    unstage(s);
    for(unsigned i=0;i<s->side*s->side;i++)evict_cell(s,s->slots+i);
    for(unsigned i=0;i<FIVE_BUNDLE_TEXTURES;i++)
        if(s->textures[i].handle)five_texture_destroy(s->textures[i].handle);
    s->texture_bytes=0;
    s->world=NULL;s->scene=NULL;
}
int five_bundle_stream_init(FiveBundleStream *s,FiveWorld *world,const FiveBundleComponent *scene,
                            const FiveBundleGrid *g){
    if(!s||s->world||!world||!scene||!scene->root||!g||five_runtime_drawing()||
       !fields(&scene->footer,scene->root,"Prepared",4)||
       !g->columns||!g->rows||g->columns>4096||g->rows>4096||
       !isfinite(g->origin.x)||!isfinite(g->origin.y)||!isfinite(g->origin.z)||
       !isfinite(g->size)||g->size<=0||!isfinite(g->origin.x+g->size*g->columns)||
       !isfinite(g->origin.z+g->size*g->rows)||!isfinite(g->far_distance)||
       !(g->near_distance>g->hysteresis&&g->hysteresis>=0&&g->near_distance+g->hysteresis<g->mid_distance&&
         g->mid_distance+g->hysteresis<g->far_distance&&g->far_distance<=3*g->size)||
       !g->work.vertices||!g->work.indices||!g->work.pixels||!g->work.capacity||!g->work.pixel_capacity||
       (g->triangles_per_slot&&!g->triangles)||(g->boxes_per_slot&&!g->boxes))return 0;
    unsigned radius=1;
    while(radius<3&&g->far_distance>radius*g->size)radius++;
    unsigned side=radius*2+1;
    if(g->triangles_per_slot>SIZE_MAX/sizeof(FiveBundleTriangle)/(side*side)||
       g->boxes_per_slot>SIZE_MAX/sizeof(FiveBounds)/(side*side))return 0;
    if(g->triangles_per_slot*side*side>g->triangle_capacity||
       g->boxes_per_slot*side*side>g->box_capacity)return 0;
    if(scene->external&&!five_stream_running())return 0;
    if(g->index){
        const Doc *b=&scene->footer;
        unsigned cells=g->columns*g->rows,root=fields(b,scene->root,"Prepared",4);
        if(g->index_capacity<cells)return 0;
        memset(g->index,0,cells*sizeof *g->index);
        for(unsigned k=0;k<2;k++){
            unsigned pairs=group(b,item(b,root,k),"map");
            if(!pairs)return 0;
            FOR_CHILD(b,pairs,i){
                unsigned cell,value=item(b,i,1);
                if(!number(b,item(b,i,0),&cell)||cell>=cells||!value||item(b,i,2))return 0;
                unsigned *entry=k?&g->index[cell].collision:&g->index[cell].packets;
                if(*entry)return 0;
                *entry=value;
            }
        }
    }
    memset(s,0,sizeof *s);
    s->grid=*g;s->side=side;s->view=*scene;s->view.owner=s;s->scene=&s->view;s->world=world;
    if(!s->grid.texture_budget)s->grid.texture_budget=8*1024*1024;
    return 1;
}
static int prepare_cell(FiveBundleStream *s,FiveBundleSlot *p){
    const FiveBundleGrid *g=&s->grid;
    const Doc *b=&s->scene->footer;
    unsigned scene=fields(b,s->scene->root,"Prepared",4),slot=p-s->slots;
    FiveBundleCollision col={.capacity=g->triangles_per_slot,.box_capacity=g->boxes_per_slot};
    if(col.capacity)col.triangles=g->triangles+slot*col.capacity;
    if(col.box_capacity)col.boxes=g->boxes+slot*col.box_capacity;
    if(cell_map(s->scene,scene,p->key,1)&&!five_bundle_collision(s->scene,p->key,&col))return 0;
    p->collision=col;
    unsigned map=cell_map(s->scene,scene,p->key,0);
    unsigned groups=group(b,map,"map");
    if(map&&!groups)return 0;
    p->mask=0;
    FOR_CHILD(b,groups,i){
        unsigned key=group(b,item(b,i,0),"tuple"),tier,bucket;
        if(!number(b,item(b,key,0),&tier)||!number(b,item(b,key,1),&bucket))return 0;
        if(tier>2||bucket||!eq(b,item(b,key,2),"surface")){s->skipped++;continue;}
        unsigned list=group(b,item(b,i,1),"list"),count=0;
        if(!list||(p->mask&(1u<<tier)))return 0;
        FOR_CHILD(b,list,j)if(++count>FIVE_BUNDLE_PARTS)return 0;
        if(count){p->counts[tier]=count;p->mask|=1u<<tier;}
    }
    p->initialized=1;
    return 1;
}
static int publish_cell(FiveBundleStream *s,FiveBundleSlot *p){
    /* Reserve extra world slots first. Existing objects remain untouched
     * when the world is full or the previous tier is no longer valid. */
    unsigned i=0;
    for(;i<p->count;i++)if(!five_world_get(s->world,p->entities[i]))return 0;
    for(;i<s->built;i++){
        p->entities[i]=five_world_add(s->world,&(FiveObject){0});
        if(!p->entities[i]){
            while(i>p->count)five_world_remove(s->world,p->entities[--i]);
            return 0;
        }
    }
    FiveMat4 transform=five_translation(cell_origin(&s->grid,p->key));
    for(i=0;i<s->built;i++){
        FiveObject *o=five_world_get(s->world,p->entities[i]);
        o->transform=transform;o->mesh=s->staged[i].mesh;
        o->material=s->staged[i].material;o->bounds=s->staged[i].bounds;
    }
    for(i=0;i<p->count;i++){
        if(i>=s->built)five_world_remove(s->world,p->entities[i]);
        five_bundle_surface_release(p->surfaces+i);
    }
    if(p->count)s->swaps++;else s->loads++;
    p->count=s->built;p->tier=p->target;
    memcpy(p->surfaces,s->staged,s->built*sizeof *s->staged);
    memset(s->staged,0,s->built*sizeof *s->staged);
    s->building=s->built=0;
    return 1;
}
static float cell_distance(const FiveBundleGrid *g,unsigned key,FiveVec3 focus){
    FiveVec3 o=cell_origin(g,key);
    float dx=fmaxf(0,fabsf(focus.x-o.x-g->size*.5f)-g->size*.5f);
    float dz=fmaxf(0,fabsf(focus.z-o.z-g->size*.5f)-g->size*.5f);
    return hypotf(dx,dz);
}
int five_bundle_stream_camera(FiveBundleStream *s,FiveVec3 eye,float fov_y,unsigned height){
    if(!s||!s->world||!isfinite(eye.x)||!isfinite(eye.y)||!isfinite(eye.z)||
       !(fov_y>.01f&&fov_y<3.14f)||!height||height>8192)return 0;
    const FiveBundleGrid *g=&s->grid;
    if(!(g->pixel_margin>=0&&g->lod_pixels>g->pixel_margin&&
         g->hd_pixels>g->lod_pixels+2*g->pixel_margin&&isfinite(g->hd_pixels)))return 0;
    s->eye=eye;s->focal_pixels=.5f*height/tanf(fov_y*.5f);return 1;
}
static unsigned cell_target(const FiveBundleStream *s,const FiveBundleSlot *p,float d){
    const FiveBundleGrid *g=&s->grid;
    if(s->focal_pixels>0){
        /* Angular diameter of a cell-sized reference sphere. Keep world
         * distance for residency and use projection only to select detail. */
        FiveVec3 center=cell_origin(g,p->key);
        float r=g->size*.5f,dx=center.x+r-s->eye.x,dz=center.z+r-s->eye.z,dy=center.y-s->eye.y;
        float q=dx*dx+dy*dy+dz*dz-r*r;
        float pixels=q>0?s->focal_pixels*g->size/sqrtf(q):INFINITY;
        float hd=g->hd_pixels,lod=g->lod_pixels;
        if(p->count){
            hd+=p->tier==0?-g->pixel_margin:g->pixel_margin;
            lod+=p->tier<=1?-g->pixel_margin:g->pixel_margin;
        }
        float steps[]={.5f,1.5f};
        return five_lod_select(pixels>=hd?0:pixels>=lod?1:2,steps,3,p->mask);
    }
    float limits[]={g->near_distance,g->mid_distance};
    if(p->count){
        limits[0]+=p->tier==0?g->hysteresis:-g->hysteresis;
        limits[1]+=p->tier<=1?g->hysteresis:-g->hysteresis;
    }
    return five_lod_select(d,limits,3,p->mask);
}
int five_bundle_stream_update(FiveBundleStream *s,FiveVec3 focus){
    if(!s||!s->world||five_runtime_drawing()||!isfinite(focus.x)||!isfinite(focus.z))return 0;
    const FiveBundleGrid *g=&s->grid;
    unsigned side=s->side;
    int r=side/2;
    float x=(focus.x-g->origin.x)/g->size,z=(focus.z-g->origin.z)/g->size;
    int cx=(int)floorf(fmaxf(-r-1,fminf(x,g->columns+r)));
    int cz=(int)floorf(fmaxf(-r-1,fminf(z,g->rows+r)));
    for(unsigned i=0;i<side*side;i++){
        FiveBundleSlot *p=s->slots+i;
        if(!p->live)continue;
        int dx=(int)(p->key%g->columns)-cx,dz=(int)(p->key/g->columns)-cz;
        if(dx< -r||dx>r||dz< -r||dz>r||cell_distance(g,p->key,focus)>=g->far_distance)
            evict_cell(s,p);
    }
    unsigned next=0;
    float best=INFINITY;
    for(int row=cz-r;row<=cz+r;row++)for(int col=cx-r;col<=cx+r;col++){
        if((unsigned)row>=g->rows||(unsigned)col>=g->columns)continue;
        unsigned key=row*g->columns+col,slot=(row%side)*side+col%side;
        float d=cell_distance(g,key,focus);
        if(d>=g->far_distance)continue;
        FiveBundleSlot *p=s->slots+slot;
        if(!p->live){p->live=1;p->key=key;}
        if(p->initialized){
            if(!p->mask)continue;
            unsigned target=cell_target(s,p,d);
            if(target!=p->target){
                if(s->building==slot+1)unstage(s);
                p->target=target;p->failed=0;
            }
            if(p->count&&p->tier==target)continue;
        }
        if(!p->failed&&d<best){best=d;next=slot+1;}
    }
    if(s->building){
        FiveBundleSlot *active=s->slots+s->building-1;
        best=cell_distance(g,active->key,focus);
        next=s->building;
    }
    if(!next)return 1;
    FiveBundleSlot *p=s->slots+next-1;
    /* The worker retains ready data in its bounded LRU after release. */
    if(s->predicted_count)forget_prediction(s,s->predicted_cell!=p->key+1);
    s->building=next;s->pending=0;
    if(!p->initialized){
        if(!prepare_cell(s,p))goto failed;
        release_ranges(s);
        if(!p->mask){s->building=0;return 1;}
        p->target=cell_target(s,p,best);
    }
    if(!five_bundle_surface(s->scene,p->key,p->target,s->built,&g->work,s->staged+s->built))goto failed;
    release_ranges(s);
    if(++s->built==p->counts[p->target]&&!publish_cell(s,p))goto failed;
    return 1;
failed:
    if(s->pending&&!s->io_error)return 1;
    unstage(s);p->failed=1;s->errors++;return 0;
}
void five_bundle_stream_retry(FiveBundleStream *s){
    if(s&&s->world)for(unsigned i=0;i<s->side*s->side;i++)s->slots[i].failed=0;
}
int five_bundle_stream_support(const FiveBundleStream *s,float x,float z,float ceiling,
                               float *height,unsigned *face,unsigned *material){
    if(!s||!s->world||!height||!face||!material||!isfinite(x)||!isfinite(z)||!isfinite(ceiling))return 0;
    int found=0;
    for(unsigned i=0;i<s->side*s->side;i++){
        const FiveBundleSlot *p=s->slots+i;
        if(!p->live||!p->collision.count)continue;
        FiveVec3 o=cell_origin(&s->grid,p->key);
        /* Only adjacent pages can share a support point on a seam. */
        float dx=x-o.x,dz=z-o.z,pad=s->grid.size*1e-6f;
        if(dx< -pad||dz< -pad||dx>s->grid.size+pad||dz>s->grid.size+pad)continue;
        float y;unsigned f,m;
        if(five_bundle_support(&p->collision,dx,dz,ceiling-o.y,&y,&f,&m)&&
           (!found||y+o.y>*height)){
            *height=y+o.y;*face=f;*material=m;found=1;
        }
    }
    return found;
}

/* Read ahead only when demanded work is idle. Predict one cell, pin at most
 * four contiguous ranges and reserve at least 3/4 of the CPU budget. */
unsigned five_bundle_stream_predict(FiveBundleStream *s,FiveVec3 focus,FiveVec3 velocity,float seconds){
    if(!s||!s->world||!s->scene->external||five_runtime_drawing())return 0;
    const FiveBundleGrid *g=&s->grid;
    float x=floorf((focus.x+velocity.x*seconds-g->origin.x)/g->size);
    float z=floorf((focus.z+velocity.z*seconds-g->origin.z)/g->size);
    if(s->building||!(seconds>0&&x>=0&&x<g->columns&&z>=0&&z<g->rows)){
        forget_prediction(s,1);return 0;
    }
    unsigned key=(unsigned)z*g->columns+(unsigned)x;
    if(cell_distance(g,key,focus)<g->far_distance){
        forget_prediction(s,0);return 0;
    }
    if(s->predicted_cell==key+1)return s->predicted_count;
    forget_prediction(s,1);
    const Doc *b=&s->scene->footer;
    unsigned scene=fields(b,s->scene->root,"Prepared",4);
    unsigned page=fields(b,cell_map(s->scene,scene,key,1),"Page",5);
    unsigned packet=surface_packet(s->scene,scene,key,0,0);
    unsigned channels=item(b,packet,4);
    unsigned arrays[]={item(b,page,1),item(b,page,2),item(b,page,4),lookup(b,channels,"Position",0),
                       lookup(b,channels,"Normal",0),lookup(b,channels,"TexCoord0",0)};
    unsigned remaining=five_stream_stats().budget_bytes/4;
    for(unsigned i=0;i<6&&s->predicted_count<4;i++){
        unsigned chunks=group(b,item(b,arrays[i],3),"bytes"),start=0,n=0;
        FOR_CHILD(b,chunks,k){
            char id[65];unsigned offset,bytes;
            if(!hash(b,k)||!string(b,k,id,sizeof id)){n=0;break;}
            unsigned pair=get(b,1,id);
            if(!pair||!number(b,pair+1,&offset)||!number(b,pair+2,&bytes)){n=0;break;}
            if(!n)start=offset;
            if(start+n!=offset){n=0;break;}
            n+=bytes;
        }
        if(!n||n>remaining)continue;
        FiveBlob h=five_stream_request(s->scene->external->name,start,n);
        if(!h)break;
        s->predicted[s->predicted_count++]=h;
        s->prefetch_requests++;remaining-=n;
    }
    if(s->predicted_count)s->predicted_cell=key+1;
    return s->predicted_count;
}
void five_bundle_stream_rebase(FiveBundleStream *s,FiveVec3 shift){
    if(!s||!s->world||!isfinite(shift.x)||!isfinite(shift.y)||!isfinite(shift.z))return;
    s->grid.origin.x-=shift.x;s->grid.origin.y-=shift.y;s->grid.origin.z-=shift.z;
    s->eye.x-=shift.x;s->eye.y-=shift.y;s->eye.z-=shift.z;
}
