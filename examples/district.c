/* Indexed district. The route starts only after the initial cells settle. */
#include "five_bundle.h"
#include "district_buildings.h"
#include <stdlib.h>
#include <psp2/kernel/processmgr.h>
#include <math.h>
#include <stdio.h>

static FiveBundleStream stream;
static FiveWorld world;
static FiveMat4 vp;
static FiveVec3 eye;
static FiveBundleFile file;
static FiveBundleComponent component;
#ifndef DISTRICT_FOOTER
#define DISTRICT_FOOTER 350000
#define DISTRICT_TOKENS 64000
#endif
static char manifest[4096],footer[DISTRICT_FOOTER];
static FiveBundleToken tokens[DISTRICT_TOKENS];
static FiveBundleCellIndex index_grid[91];
static FiveBundleTriangle triangles[98];
static FiveSurfaceVertex vertices[9216];
static uint16_t indices[9216];
static uint32_t pixels[256*256];
static uint64_t start,last;
static unsigned misses,frames,slow,peak;
static unsigned peak_surfaces,peak_textures,peak_slot,peak_staged,peak_payload;
static FiveDrawWorker *worker;
static FiveDrawList serial;
static FiveBounds blockers[25];
static FiveMesh roof,adjust;
static unsigned budget=250000,extras,speed=100;
static unsigned target_calls,checked_frames,bad_frames;
static FiveMaterial roof_material;
enum { MAX_VARIANTS=24 };
static unsigned tile_size=128;
static unsigned variants,images,grouped,issued,changes;
static FiveTexture patterns[MAX_VARIANTS];
static FiveMaterial palette[MAX_VARIANTS];
/* Preserve the same 32x32 pattern in UV space at every resolution.
 * At 64 px a BC1 block spans four cells, each two pixels square. */
static unsigned tile_selector(unsigned x,unsigned y,unsigned phase){
    return (x+3*y+phase)%32<16?2:1;
}
static int make_tiles(void){
    if(tile_size<64||tile_size>1024||(tile_size&(tile_size-1)))return 0;
    unsigned side=tile_size/4,bytes=side*side*8;
    uint32_t *blocks=malloc(bytes);
    if(!blocks)return 0;
    for(unsigned i=0;i<images;i++){
        for(unsigned y=0;y<side;y++)for(unsigned x=0;x<side;x++){
            unsigned k=2*(y*side+x),bits=0;
            if(side==16){
                for(unsigned v=0;v<2;v++)for(unsigned u=0;u<2;u++)
                    bits|=(tile_selector(2*x+u,2*y+v,i)*0x505u)<<(16*v+4*u);
            }else bits=tile_selector(x*32/side,y*32/side,i)*0x55555555u;
            blocks[k]=0xbdf7ffffu;
            blocks[k+1]=bits;
        }
        patterns[i]=five_texture_bc(tile_size,tile_size,1,blocks,bytes);
        if(!patterns[i]){free(blocks);return 0;}
    }
    free(blocks);
    return 1;
}
static int make_palette(void){
    if(!variants)return !images&&!grouped;
    if(target_calls!=200||variants>MAX_VARIANTS||!images||images>variants||grouped>1)return 0;
    if(!make_tiles())return 0;
    for(unsigned i=0;i<variants;i++){
        palette[i]=five_material_create(&(FiveMaterialDesc){.texture=patterns[i%images],
            .tint={.50f+.006f*i,.56f,.60f,1}});
        if(!palette[i])return 0;
    }
    return 1;
}
static FiveMaterial select_material(FiveMaterial original){
    if(!variants)return original;
    unsigned index=grouped?issued*variants/target_calls:issued%variants;
    if(issued&&index%images!=(grouped?(issued-1)*variants/target_calls:(issued-1)%variants)%images)changes++;
    issued++;
    return palette[index%variants];
}
static FiveEntity panels[50];
static unsigned stress,parallel,hidden,worker_errors,panels_drawn,window_us,wait_us;
static int last_column=-1;
static FiveMesh grid_mesh(unsigned nx,unsigned nz){
    /* 25 unique rooftop placements, one reusable indexed corrugated panel.
     * 40x50, 100x50 or 100x100 quads produce the three requested loads. */

    unsigned count=(nx+1)*(nz+1),n=nx*nz*6;
    FiveSurfaceVertex *v=malloc(count*sizeof *v);
    uint16_t *ix=malloc(n*sizeof *ix);
    if(!v||!ix){free(v);free(ix);return 0;}
    unsigned j=0;
    for(unsigned z=0;z<=nz;z++)for(unsigned x=0;x<=nx;x++){
        unsigned i=z*(nx+1)+x;
        float u=(float)x/nx,t=(float)z/nz;
        v[i]=(FiveSurfaceVertex){u,(x%2)*.04f,t,0,1,0,u,t};
        if(x<nx&&z<nz){
            ix[j++]=i;ix[j++]=i+nx+1;ix[j++]=i+1;
            ix[j++]=i+1;ix[j++]=i+nx+1;ix[j++]=i+nx+2;
        }
    }
    FiveMesh grid=five_surface_compact(v,count,ix,n);free(v);free(ix);
    return grid;
}
static int build_panels(void){
    if(target_calls){
        roof=grid_mesh(50,200);adjust=grid_mesh(49,200);
        if(!adjust)return 0;
    }else roof=grid_mesh(stress==100?40:100,stress==500?100:50);
    roof_material=five_material_create(&(FiveMaterialDesc){.tint={.41f,.46f,.50f,1}});
    if(!roof||!roof_material)return 0;
    for(unsigned i=0;i<50;i++){
        panels[i]=five_world_add(&world,&(FiveObject){.mesh=roof,.material=roof_material,
            .bounds={{0,0,0},{1,.04f,1}}});
        if(!panels[i])return 0;
    }
    return 1;
}
static void place_panels(float x){
    int col=(int)floorf(x/80);
    if(col==last_column)return;
    last_column=col;
    for(unsigned i=0;i<25;i++){
        unsigned gx=col+i%5,gz=14+i/5;
        const unsigned short *b=buildings[(gz/5*13+gx/5)*25+(gz%5)*5+gx%5];
        float bx=b[0],bz=b[1],w=b[2],d=b[3],h=b[4];
        blockers[i]=(FiveBounds){{bx+.2f,1,bz+.2f},{bx+w-.2f,h-.2f,bz+d-.2f}};
        FiveMat4 m=five_translation((FiveVec3){bx+1,h+.25f,bz+1});
        m.m[0]=w-2;m.m[10]=d-2;
        five_world_get(&world,panels[i])->transform=m;
        /* A smaller interior panel entirely hidden inside the solid. */
        m.m[12]=bx+4;m.m[13]=h*.5f;m.m[14]=bz+4;m.m[0]=w-8;m.m[10]=d-8;
        five_world_get(&world,panels[25+i])->transform=m;
    }
}
unsigned district_effect;
FiveTexture district_detail;
static int effect_load(void){
#ifndef FIVE_DISTRICT_EFFECTS
    return !district_effect;
#else
    if(district_effect<1||district_effect>6||tile_size!=256||variants!=24||images!=24||grouped)return 0;
    if(district_effect==4||district_effect==6){
        for(unsigned y=0;y<256;y++)for(unsigned x=0;x<256;x++){
            float dx=.45f*sinf(x*.19634954f),dy=.45f*cosf(y*.19634954f);
            float dz=sqrtf(1-dx*dx-dy*dy);
            pixels[y*256+x]=0xff000000u|((unsigned)(128+127*dz)<<16)|
                ((unsigned)(128+127*dy)<<8)|(unsigned)(128+127*dx);
        }
        district_detail=five_texture_rgba(256,256,pixels);
        if(!district_detail)return 0;
    }
    if(district_effect==3||district_effect==6){
        /* The extra tessellation panels are a main-pass load, not buildings. */
        for(unsigned i=0;i<50;i++)five_world_get(&world,panels[i])->no_shadow=1;
        return five_shadow_configure(&(FiveShadowConfig){512,15,49,1,.002f,.8f});
    }
    return 1;
#endif
}
static void effect_update(FiveVec3 focus){
    if(district_effect==3||district_effect==6){
        float x=floorf(focus.x/50)*50+25;
        FiveMat4 view=five_look_at((FiveVec3){x+550,1000,1720},(FiveVec3){x,0,1400},(FiveVec3){0,0,1});
        FiveMat4 light=five_multiply(five_orthographic(-370,370,-370,370,100,2200),view);
        if(!five_shadow_scene(&world,&light))worker_errors++;
    }
    if(district_effect==5||district_effect==6){
        FiveLocalLight lights[4]={0};
        for(unsigned i=0;i<4;i++){
            lights[i].position=(FiveVec3){focus.x+(i&1?120:-60),120,focus.z+(i&2?90:-90)};
            lights[i].color[i%3]=1;lights[i].radius=240;lights[i].intensity=1.4f;
        }
        if(!five_local_lights_set(lights,4))worker_errors++;
    }
}
#include "district_extras.inc"
static unsigned layer_mask,layer_calls,layer_triangles,layer_errors;
#ifdef DISTRICT_LAYERS
#include "district_layers.inc"
#endif
static int load(void *user){
    (void)user;
    FiveBundle catalog;
    FiveLighting sun={{.55f,1,.32f},{.56f,.58f,.62f},{.65f,.60f,.54f}};
    five_world_init(&world);
    FILE *settings=fopen("ux0:data/fiveengine/route.txt","rb");
    if(settings){
        int ok=fscanf(settings,"%u %u %u %u %u %u %u %u %u %u %u %u",&stress,&parallel,&target_calls,&variants,&images,&grouped,&tile_size,&district_effect,&budget,&extras,&speed,&layer_mask)>=2;fclose(settings);
        if(!ok||(stress&&stress!=100&&stress!=250&&stress!=500))return 0;
    }
#ifdef DISTRICT_EXTERNAL
    if(stress||target_calls||extras||variants)return 0;
#endif
    if(target_calls&&(stress!=250||target_calls<50||target_calls>1000))return 0;
    if(budget<250000||budget>2000000||budget%250000||extras>3||(speed!=50&&speed!=100))return 0;
    if(!make_palette()||(stress&&!build_panels())||!effect_load()||!extra_load())return 0;
    if(parallel&&!(worker=five_draw_worker_create()))return 0;
    if(!five_stream_start(6*1024*1024))return 0;
    if(!five_bundle_load(&catalog,manifest,sizeof manifest,"DEMO1",FIVE_BUNDLE_INSPECT,tokens,DISTRICT_TOKENS)||
       !five_bundle_file(&catalog,"city","component",&file)||
       !five_bundle_index_load(&file,footer,sizeof footer,tokens,DISTRICT_TOKENS,&component))return 0;
#ifdef DISTRICT_LAYERS
    if(!layers_load())return 0;
#else
    if(layer_mask)return 0;
#endif
    FiveBundleGrid grid={.columns=13,.rows=7,.size=400,.near_distance=175,.mid_distance=625,
        .far_distance=1000,.hysteresis=35,.work={vertices,indices,9216,pixels,256*256},
        .triangles=triangles,.triangles_per_slot=2,.triangle_capacity=98,.texture_budget=524288,
        .compact_vertices=1,.native_bc=1,.hd_pixels=470,.lod_pixels=235,.pixel_margin=18,
        .index=index_grid,.index_capacity=91};
    return five_lighting_set(&sun)&&five_bundle_stream_init(&stream,&world,&component,&grid)&&
           five_debug_start(31338,"ux0:data/fiveengine");
}
static void update(void *user,const FiveInput *input,float dt){
    (void)user;(void)input;(void)dt;
    uint64_t now=sceKernelGetProcessTimeWide();
    if(last){
        unsigned us=(unsigned)(now-last);
        if(us>33333)slow++;
        if(us>peak)peak=us;
        frames++;
    }
    last=now;
    float t=start?(now-start)*.000001f:0;
    float duration=2000.f/speed,travel=fminf(duration,fmaxf(0,t-7));
    FiveVec3 focus={1400+travel*speed,0,1400};
    eye=(FiveVec3){focus.x-190,205,focus.z+168};
    float velocity=travel>0&&travel<duration?speed:0;
    FiveVec3 aim={focus.x+90,30,focus.z-70};
#ifdef DISTRICT_DYNAMIC
    velocity=route(t,&focus);
    aim=target;
#endif
    if(district_effect)effect_update(focus);
    if(extras)extra_update(t);
    if(stress)place_panels(focus.x);
    five_bundle_stream_camera(&stream,eye,1.04f,544);
    five_bundle_stream_update(&stream,focus);
    five_bundle_stream_predict(&stream,focus,(FiveVec3){velocity,0,0},12);
    unsigned lod[3]={0},waiting=0,resident=0,largest=0,active_textures=0;
    unsigned payload=0;
    for(unsigned i=0;i<FIVE_BUNDLE_TEXTURES;i++)if(stream.textures[i].refs){
        active_textures++;
        payload+=stream.textures[i].bytes;
    }
    for(unsigned i=0;i<49;i++){
        FiveBundleSlot *p=stream.slots+i;
        resident+=p->count;
        if(p->count>largest)largest=p->count;
        if(p->count)lod[p->tier]++;
        if(p->live&&(!p->initialized||!p->count||p->tier!=p->target))waiting++;
    }
    if(peak_surfaces<resident)peak_surfaces=resident;
    if(peak_staged<resident+stream.built)peak_staged=resident+stream.built;
    if(peak_textures<active_textures)peak_textures=active_textures;
    if(peak_payload<payload)peak_payload=payload;
    if(peak_slot<largest)peak_slot=largest;
    if(!start&&!waiting&&stream.loads)start=now;
    float h;unsigned face,material;
    int supported=five_bundle_stream_support(&stream,focus.x,focus.z,2,&h,&face,&material)&&h==0;
#ifdef DISTRICT_DYNAMIC
    placements_update();
    if(jumped){
        unsigned elapsed=(unsigned)(now-jumped);
        if(!supported){tele_frames++;if(elapsed>tele_us)tele_us=elapsed;}
        if(!waiting&&supported){if(elapsed>settle_us)settle_us=elapsed;jumped=0;}
    }
    if(start&&!supported&&stage!=7)misses++;
#else
    if(start&&!supported)misses++;
#endif
    FiveMat4 view=five_look_at(eye,aim,(FiveVec3){0,1,0});
    vp=five_multiply(five_perspective(1.04f,960.f/544.f,2,1200),view);
    uint64_t prepare_time=sceKernelGetProcessTimeWide();
    if(worker){
        if(!five_draw_worker_begin(worker,&world,&vp,eye,blockers,stress?25:0))worker_errors++;
    }else five_draw_prepare(&serial,&world,&vp,eye,blockers,stress?25:0);
    window_us+=sceKernelGetProcessTimeWide()-prepare_time;
    static float previous,prev_swap;
    const FiveStats *stats=five_stats();
    if((stats->fps!=previous||stats->swap_ms!=prev_swap)&&stats->fps>0){
        previous=stats->fps;prev_swap=stats->swap_ms;
        FILE *f=fopen("ux0:data/fiveengine/district.jsonl","ab");
        if(f){
            fprintf(f,"{\"frame\":%u,\"t\":%.4f,\"x\":%.1f,\"hd\":%u,\"lod\":%u,\"slod\":%u,"
                "\"waiting\":%u,\"errors\":%u,\"loads\":%u,\"swaps\":%u,\"evictions\":%u,"
                "\"requests\":%u,\"ahead\":%u,\"hits\":%u,\"uploads\":%u,\"texture_bytes\":%u,"
                "\"misses\":%u,\"fps\":%.2f,\"frames\":%u,\"over33\":%u,\"peak_us\":%u,"
                "\"stress\":%u,\"parallel\":%u,\"culled\":%u,\"panels\":%u,\"worker_errors\":%u,"
                "\"bc\":%u,\"prep_us\":%u,\"join_us\":%u,\"target\":%u,\"checked\":%u,\"bad\":%u,\"variants\":%u,\"images\":%u,\"grouped\":%u,\"changes\":%u,\"tile_size\":%u,\"effect\":%u,\"detail\":%u,\"budget\":%u,\"extras\":%u,\"speed\":%u,\"resident\":%u,\"largest\":%u,\"active_textures\":%u,\"skipped\":%u,\"peak_resident\":%u,\"peak_staged\":%u,\"peak_textures\":%u,\"peak_slot\":%u,\"peak_payload\":%u,\"mask\":%u,\"layer_calls\":%u,\"layer_triangles\":%u,\"layer_errors\":%u",
                stats->frames,t,focus.x,lod[0],lod[1],lod[2],waiting,stream.errors,stream.loads,stream.swaps,
                stream.evictions,stream.requests,stream.prefetch_requests,stream.texture_hits,stream.texture_uploads,
                stream.texture_bytes,misses,stats->fps,frames,slow,peak,stress,parallel,hidden,panels_drawn,
                worker_errors,stream.compressed_uploads,window_us,wait_us,target_calls,checked_frames,bad_frames,variants,images,grouped,changes,tile_size,district_effect,district_detail!=0,budget,extras,speed,resident,largest,active_textures,stream.skipped,
                peak_surfaces,peak_staged,peak_textures,peak_slot,peak_payload,layer_mask,layer_calls,layer_triangles,layer_errors);
#ifdef DISTRICT_DYNAMIC
            fprintf(f,",\"stage\":%u,\"velocity\":%.4f,\"reads\":%u,\"drops\":%u,\"active\":%u,\"poses\":%u,\"skin_total\":%u,\"jump_frames\":%u,\"jump_us\":%u,\"settle_us\":%u,\"jumps\":%u,\"drawn\":[%u,%u,%u,%u,%u]",
                stage,velocity,reads,drops,active,poses,skin_total,tele_frames,tele_us,settle_us,jumps,
                drawn[0],drawn[1],drawn[2],drawn[3],drawn[4]);
#endif
            fputs("}\n",f);
            fclose(f);
        }
        slow=frames=peak=window_us=wait_us=0;
    }
}
/* Emit the city unchanged. Fill the exact remaining triangle budget with
 * complete roof grids. 49 and 50 columns are coprime, so only one roof
 * needs a different width. The geometry is independent of target_calls. */
static int fixed_load(const FiveDrawList *list){
    issued=changes=0;
    const FiveObject *visible[50];
    unsigned count=0;
    for(unsigned i=0;i<list->count;i++){
        const FiveObject *o=world.objects+list->order[i];
        if(o->mesh==roof){
            if(count==50)return 0;
            visible[count++]=o;
        }else five_surface_draw(o->mesh,select_material(o->material),&o->transform,&vp);
    }
    const FiveStats *st=five_stats();
    if(count<14||st->triangles>=budget||st->triangles%2||st->draw_calls+count>target_calls)return 0;
    unsigned quads=(budget-st->triangles)/2,calls=target_calls-st->draw_calls;
    unsigned special=100+(50-quads%50)%50;
    if(quads<=49*special)return 0;
    unsigned rows=(quads-49*special)/50;
    for(unsigned i=0;i<count;i++){
        unsigned lines=i?rows/(count-1)+(i-1<rows%(count-1)):special;
        unsigned parts=calls/count+(i<calls%count),total=lines*(i?50:49);
        if(!lines||!parts||parts>total)return 0;
        /* Tile dense roofs into contiguous strips that fit the U16 grid.
         * Each strip uses the first rows of the same mesh, without overlap. */
        if(lines>200){
            for(unsigned j=0;j<parts;j++){
                unsigned first=lines*j/parts,end=lines*(j+1)/parts;
                if(end<=first||end-first>200)return 0;
                FiveMat4 strip=visible[i]->transform;
                strip.m[14]+=strip.m[10]*first/lines;
                strip.m[10]*=200.f/lines;
                five_surface_draw_range(roof,select_material(roof_material),&strip,&vp,0,100*(end-first));
            }
            continue;
        }
        FiveMat4 model=visible[i]->transform;
        model.m[10]*=200.f/lines;
        for(unsigned j=0;j<parts;j++){
            unsigned first=total*j/parts,end=total*(j+1)/parts;
            five_surface_draw_range(i?roof:adjust,select_material(roof_material),&model,&vp,first*2,(end-first)*2);
        }
    }
    if(variants&&(issued!=target_calls||st->material_hits!=target_calls-variants||
       changes!=(images==1?0:grouped?variants-1:target_calls-1)))return 0;
    if(st->draw_calls!=target_calls||st->triangles!=budget)return 0;
    return !extras||extra_draw(st);
}
static void draw(void *user){
    (void)user;
    uint64_t before=sceKernelGetProcessTimeWide();
    const FiveDrawList *list=worker?five_draw_worker_finish(worker):&serial;
    wait_us+=sceKernelGetProcessTimeWide()-before;
    if(!list){worker_errors++;return;}
    hidden=list->occluded;panels_drawn=0;
    for(unsigned i=0;stress&&i<list->count;i++)if(list->order[i]<50)panels_drawn++;
    if(target_calls&&start){
        checked_frames++;
        if(!fixed_load(list))bad_frames++;
    }else five_draw_submit(list);
#ifdef DISTRICT_LAYERS
    layers_draw();
#endif
}
static void unload(void *user){
    (void)user;
#ifdef DISTRICT_LAYERS
    layers_unload();
#endif
    extra_unload();
    if(district_effect)five_shadow_scene(NULL,NULL);
    if(district_detail)five_texture_destroy(district_detail);
    five_draw_worker_destroy(worker);five_bundle_stream_shutdown(&stream);
    for(unsigned i=0;i<variants&&i<MAX_VARIANTS;i++)if(palette[i])five_material_destroy(palette[i]);
    for(unsigned i=0;i<images&&i<MAX_VARIANTS;i++)if(patterns[i])five_texture_destroy(patterns[i]);
    if(adjust)five_mesh_destroy(adjust);
    if(roof)five_mesh_destroy(roof);
    if(roof_material)five_material_destroy(roof_material);
}
int main(void){
    return five_run(&(FiveConfig){"app0:",0,.15f,FIVE_RGBA(158,196,222,255)},
        &(FiveApplication){load,update,draw,unload,0});
}
