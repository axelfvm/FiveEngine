#include "five_bundle.h"
#include <string.h>
#define CHECK(x) do{if(!(x))return __LINE__;}while(0)
static FiveBundleToken arena[16384],scratch[32768];
typedef struct {char task[64],role[64];unsigned size;unsigned char payload[];} Request;
#include "internal/content.h"
static const unsigned char *page;
static unsigned length,offset,requested;
static const char *expected;
static int external,corrupt;
static unsigned pins;
static struct { unsigned bytes,wait; unsigned char data[1024]; } chunks[16];
/* The host satisfies exact range reads. No payload is mapped in this probe. */
static int host_read(void *source,unsigned start,void *dst,unsigned n){
    (void)source;
    register unsigned off __asm__("r0")=start;
    register void *out __asm__("r1")=dst;
    register unsigned size __asm__("r2")=n;
    __asm__ volatile("svc #7" : "+r"(off) : "r"(out),"r"(size) : "memory","cc");
    return off==n;
}
int five_stream_running(void){return 1;}
static int drawing;
int five_runtime_drawing(void){return drawing;}
const char *five_runtime_root(void){return "app0:";}
FiveStreamStats five_stream_stats(void){return (FiveStreamStats){.budget_bytes=65536};}
FiveBlob five_stream_request(const char *name,uint32_t start,unsigned bytes){
    if(strcmp(name,expected)||start>length||bytes>length-start)return 0;
    if(external){
        for(unsigned i=0;i<16;i++)if(!chunks[i].bytes){
            if(bytes>1024||!host_read(NULL,start,chunks[i].data,bytes))return 0;
            if(corrupt)chunks[i].data[0]^=1;
            chunks[i].bytes=bytes;chunks[i].wait=1;pins++;
            return i+1;
        }
        return 0;
    }
    offset=start;requested=bytes;return 1;
}
FiveBlob five_stream_request_checked(const char *name,uint32_t start,unsigned bytes,uint32_t crc){
    return five_stream_request(name,start,bytes)&&(five_crc32_step(UINT32_MAX,page+start,bytes)^UINT32_MAX)==crc;
}
FiveStreamState five_stream_state(FiveBlob b){
    if(external&&chunks[b-1].wait){chunks[b-1].wait=0;return FIVE_STREAM_READING;}
    return FIVE_STREAM_READY;
}
void five_stream_release(FiveBlob b){if(external){pins--;chunks[b-1].bytes=0;}}
void five_stream_discard(FiveBlob b){five_stream_release(b);}
const void *five_stream_data(FiveBlob b,unsigned *n){if(external){*n=chunks[b-1].bytes;return chunks[b-1].data;}*n=requested;return page+offset;}
FiveMesh five_surface_from_memory(const void *data,size_t n){return n>16&&!memcmp(data,"F5M1",4);}
static int fail_mesh,tracked,mip_test;
FiveMesh five_surface_create(const FiveSurfaceVertex *v,unsigned n,const uint16_t *ix,unsigned count){
    if(fail_mesh||n!=3||count!=3||ix[2]!=2||v[0].ny!=1||v[1].u!=1||v[2].v!=1)return 0;
    tracked++;return 2;
}
FiveMesh five_surface_compact(const FiveSurfaceVertex *v,unsigned n,const uint16_t *ix,unsigned count){
    return five_surface_create(v,n,ix,count);
}
FiveTexture five_texture_bc(unsigned w,unsigned h,unsigned dxt,const void *p,unsigned n){
    if(n!=w*h/(dxt==1?2:1)||!p)return 0;
    tracked++;return 2;
}
static unsigned bc_levels_seen;
FiveTexture five_texture_bc_levels(unsigned w,unsigned h,unsigned dxt,const void *p,unsigned n,unsigned levels){
    unsigned total=0;for(unsigned l=0;l<levels;l++)total+=((w>>l)/4)*((h>>l)/4)*(dxt==1?8:16);
    if(!levels||n!=total||!p)return 0;
    bc_levels_seen=levels;tracked++;return 2;
}
void five_mesh_destroy(FiveMesh m){if(m==2)tracked--;}
FiveTexture five_texture_rgba(unsigned w,unsigned h,const uint32_t *p){if(((w==2&&h==2)||mip_test)&&p){tracked++;return 2;}return w&&h&&p;}
void five_texture_destroy(FiveTexture t){if(t==2)tracked--;}
FiveMaterial five_material_create(const FiveMaterialDesc *d){if(d->texture==2){tracked++;return 2;}return d->texture!=0;}
void five_material_destroy(FiveMaterial m){if(m==2)tracked--;}
static int stream_test(const FiveBundleComponent *c,FiveBundleWorkspace work,int extended){
    static FiveBundleStream stream;
    static FiveWorld world;
    static FiveBundleTriangle triangles[25];
    FiveBundleCellIndex index[10];
    FiveBundleGrid grid={.index=index,.index_capacity=10,.texture_budget=4096,.origin={10,7,-22},.size=2,.near_distance=.5f,.mid_distance=1.5f,
        .far_distance=3,.hysteresis=.1f,.columns=extended?10:1,.rows=1,.work=work,
        .triangles=triangles,.triangles_per_slot=1,.triangle_capacity=24};
    five_world_init(&world);
    CHECK(!five_bundle_stream_init(&stream,&world,c,&grid));
    grid.triangle_capacity=25;
    CHECK(five_bundle_stream_init(&stream,&world,c,&grid));
    FiveVec3 focus={11,0,-21};
    CHECK(five_bundle_stream_update(&stream,focus)&&tracked==3&&stream.loads==1);
    FiveEntity e=stream.slots[0].entities[0];
    FiveObject *o=five_world_get(&world,e);
    CHECK(o&&o->transform.m[12]==10&&o->transform.m[13]==7&&o->transform.m[14]==-22);
    CHECK(o->bounds.min.y==3&&o->bounds.max.x==2);
    float y;unsigned face,mat;
    CHECK(five_bundle_stream_support(&stream,10.5f,-21,12,&y,&face,&mat)&&y==10.5f&&mat==7);
    CHECK(!five_bundle_stream_support(&stream,10.5f,-21,10,&y,&face,&mat));
    drawing=1;
    CHECK(!five_bundle_stream_update(&stream,(FiveVec3){100,0,100}));
    five_bundle_stream_shutdown(&stream);
    CHECK(stream.world&&tracked==3&&five_world_get(&world,e));
    drawing=0;
    focus.x=12.55f;
    CHECK(five_bundle_stream_update(&stream,focus)&&!stream.swaps);
    focus.x=12.75f;fail_mesh=1;
    CHECK(!five_bundle_stream_update(&stream,focus)&&stream.errors==1&&tracked==3);
    CHECK(five_world_get(&world,e)&&stream.slots[0].tier==0);
    CHECK(five_bundle_stream_update(&stream,focus)&&stream.errors==1);
    fail_mesh=0;five_bundle_stream_retry(&stream);
    CHECK(five_bundle_stream_update(&stream,focus)&&stream.swaps==1&&stream.slots[0].tier==1);
    focus.x=14;
    for(unsigned i=0;i<5;i++)CHECK(five_bundle_stream_update(&stream,focus));
    CHECK(stream.swaps==2&&stream.slots[0].tier==2&&tracked==3);
    CHECK(five_bundle_stream_support(&stream,10.5f,-21,12,&y,&face,&mat)&&y==10.5f);
    focus.x=21;
    CHECK(five_bundle_stream_update(&stream,focus)&&stream.evictions==1);
    CHECK(!five_world_get(&world,e)&&!five_bundle_stream_support(&stream,10.5f,-21,12,&y,&face,&mat));
    if(extended){
        CHECK(stream.built==1&&tracked==3&&!world.objects[0].live);
        CHECK(five_bundle_stream_support(&stream,20.5f,-21,12,&y,&face,&mat)&&y==10.5f);
        focus.x=29;
        CHECK(five_bundle_stream_update(&stream,focus)&&tracked==1&&!stream.built);
        CHECK(five_bundle_stream_support(&stream,28.5f,-21,12,&y,&face,&mat)&&y==10.5f);
        for(unsigned i=1;i<FIVE_WORLD_CAPACITY;i++)world.objects[i].live=1;
        focus.x=21;
        CHECK(five_bundle_stream_update(&stream,focus)&&tracked==3);
        CHECK(!five_bundle_stream_update(&stream,focus)&&tracked==1&&!world.objects[0].live);
        CHECK(world.objects[1].live);
        world.objects[1].live=0;
        five_bundle_stream_retry(&stream);
        CHECK(five_bundle_stream_update(&stream,focus)&&tracked==3);
        CHECK(five_bundle_stream_update(&stream,focus)&&tracked==5);
        CHECK(world.objects[0].live&&world.objects[1].live&&world.objects[0].transform.m[12]==20);
        focus.x=24;
        for(unsigned i=0;i<5;i++)CHECK(five_bundle_stream_update(&stream,focus));
        CHECK(stream.swaps==2&&tracked==5);
    }
    if(!extended){
        stream.grid.hd_pixels=200;stream.grid.lod_pixels=100;stream.grid.pixel_margin=10;
        focus.x=11;
        CHECK(five_bundle_stream_camera(&stream,(FiveVec3){11,7,-25},1.5f,544));
        CHECK(five_bundle_stream_update(&stream,focus)&&stream.slots[0].tier==1);
        CHECK(five_bundle_stream_camera(&stream,(FiveVec3){11,7,-25},.4f,544));
        CHECK(five_bundle_stream_update(&stream,focus)&&stream.slots[0].tier==0);
    }
    CHECK(stream.texture_uploads==1&&stream.texture_hits>=2&&stream.texture_bytes==4096);
    five_bundle_stream_shutdown(&stream);
    CHECK(!tracked&&!world.objects[0].live&&!stream.world);
    if(extended)CHECK(!world.objects[1].live&&world.objects[2].live);
    return 0;
}
static int disk_test(const FiveBundleFile *f,int extended){
    static char footer[32768];
    static FiveBundleStream s;
    static FiveWorld world;
    FiveBundleComponent c;
    FiveSurfaceVertex v[3];uint16_t ix[3];uint32_t pixels[4];
    FiveBundleTriangle triangles[25];
    FiveBundleCellIndex index[10];
    FiveBundleGrid grid={.index=index,.index_capacity=10,.texture_budget=4096,.origin={10,7,-22},
        .size=2,.near_distance=.5f,.mid_distance=1.5f,.far_distance=3,.hysteresis=.1f,
        .columns=extended?10:1,.rows=1,.work={v,ix,3,pixels,4},
        .triangles=triangles,.triangles_per_slot=1,.triangle_capacity=25};
    CHECK(five_bundle_index(f,host_read,NULL,footer,sizeof footer,scratch,32768,&c)&&!c.payload);
    expected=f->name;length=f->bytes;external=1;
    five_world_init(&world);
    CHECK(five_bundle_stream_init(&s,&world,&c,&grid));
    FiveVec3 focus={11,0,-21};
    CHECK(five_bundle_stream_update(&s,focus)&&s.pending&&pins&&!tracked);
    CHECK(five_bundle_stream_update(&s,(FiveVec3){-100,0,0})&&!pins&&s.cancelled==1);
    corrupt=1;
    CHECK(five_bundle_stream_update(&s,focus)&&s.pending);
    CHECK(!five_bundle_stream_update(&s,focus)&&s.errors==1&&!pins&&!tracked);
    corrupt=0;five_bundle_stream_retry(&s);
    for(unsigned i=0;i<16;i++)CHECK(five_bundle_stream_update(&s,focus));
    CHECK(s.loads==1&&!pins&&tracked==3&&s.texture_uploads==1);
    if(extended){
        FiveVec3 velocity={10,0,0};
        CHECK(five_bundle_stream_predict(&s,focus,velocity,1)==4&&pins==4);
        CHECK(five_bundle_stream_predict(&s,focus,velocity,1)==4&&s.prefetch_requests==4);
        velocity.x=-10;
        CHECK(!five_bundle_stream_predict(&s,focus,velocity,1)&&!pins);
        CHECK(five_bundle_stream_predict(&s,focus,(FiveVec3){18,0,0},1)==3&&pins==3);
        CHECK(!five_bundle_stream_predict(&s,focus,velocity,0)&&!pins);
    }
    unsigned reads=s.requests;
    for(unsigned i=0;i<5;i++)CHECK(five_bundle_stream_update(&s,focus));
    CHECK(reads==s.requests);
    focus.x=14;
    for(unsigned i=0;i<16;i++)CHECK(five_bundle_stream_update(&s,focus));
    CHECK(s.swaps==1&&s.texture_uploads==1&&s.texture_hits==1&&tracked==3&&!pins);
    five_bundle_stream_shutdown(&s);
    CHECK(!pins&&!tracked);
    external=0;
    return 0;
}
static int mip_probe(const FiveBundleFile *f){
    static char footer[32768];
    static FiveBundleStream s;
    static FiveWorld world;
    FiveBundleComponent c;
    FiveSurfaceVertex v[3];uint16_t ix[3];uint32_t pixels[16]={0};
    FiveBundleTriangle triangles[25];
    FiveBundleGrid grid={.texture_budget=8192,.origin={10,7,-22},
        .size=2,.near_distance=.5f,.mid_distance=1.5f,.far_distance=3,.hysteresis=.1f,
        .columns=1,.rows=1,.work={v,ix,3,pixels,16},
        .triangles=triangles,.triangles_per_slot=1,.triangle_capacity=25};
    CHECK(five_bundle_index(f,host_read,NULL,footer,sizeof footer,scratch,32768,&c));
    external=mip_test=1;expected=f->name;length=f->bytes;
    five_world_init(&world);
    CHECK(five_bundle_stream_init(&s,&world,&c,&grid));
    float focus[]={11,13,14};
    unsigned colors[]={0xff0000ff,0xff00ff00,0xffff0000};
    for(unsigned i=0;i<3;i++){
        for(unsigned j=0;j<14;j++)CHECK(five_bundle_stream_update(&s,(FiveVec3){focus[i],0,-21}));
        CHECK(!pins&&s.texture_uploads==i+1&&s.slots[0].tier==i);
        CHECK(pixels[0]==colors[i]&&pixels[(16u>>(i*2))-1]==colors[i]);
    }
    CHECK(s.texture_evictions==1&&s.texture_bytes==8192);
    five_bundle_stream_shutdown(&s);
    CHECK(!tracked&&!pins);
    external=mip_test=0;
    return 0;
}
/* The runner sends one file at a time, independently of the catalog. */
int probe(const char *json,unsigned n,const char *format,Request *r){
    FiveBundle b;
    CHECK(!five_bundle_open(&b,json,n,format,FIVE_BUNDLE_PLAY,arena,16384));
    CHECK(!five_bundle_open(&b,json,n,format,FIVE_BUNDLE_INSPECT,arena,3));
    int ok=five_bundle_open(&b,json,n,format,FIVE_BUNDLE_INSPECT,arena,16384);
    if(!r){CHECK(!ok&&!b.tasks);return 0;}
    CHECK(ok&&!b.ready);
    FiveBundleFile f;
    CHECK(!five_bundle_file(&b,r->task,"missing",&f));
    CHECK(five_bundle_file(&b,r->task,r->role,&f));
    if(r->task[0]=='m'&&r->task[1]=='i'&&r->task[2]=='p')
        return r->size==0xffffffffu?mip_probe(&f):0;
    if(r->size==0xffffffffu)return disk_test(&f,!strcmp(r->task,"tiles"));
    unsigned char *p=r->payload;
    unsigned size=r->size;
    CHECK(five_bundle_verify(&f,p,size));
    CHECK(!five_bundle_verify(&f,p,size+1));
    if(size){
        p[0]^=1;
        CHECK(!five_bundle_verify(&f,p,size));
        p[0]^=1;
    }
    if(!strcmp(f.kind,"city")){
        FiveBundleCity city;
        CHECK(five_bundle_city(&b,r->task,&city));
        CHECK(city.desc.file==city.file.name&&!strcmp(city.desc.file,f.name));
        CHECK((city.desc.columns==1||city.desc.columns==3)&&city.desc.rows==1&&city.desc.size==2);
        CHECK(city.desc.origin.x==10&&city.desc.origin.z==-22);
        CHECK(!memcmp(p,"F5C1",4));
        static FiveWorld world;
        static FiveCity loaded;
        page=p;length=size;expected=f.name;
        city.desc.near_distance=.5f;city.desc.mid_distance=2;
        city.desc.mesh_budget=city.desc.texture_budget=65536;
        five_world_init(&world);
        CHECK(five_city_init(&loaded,&world,&city.desc));
        for(unsigned i=0;i<12;i++)five_city_update(&loaded,(FiveVec3){11,0,-21});
        CHECK(loaded.stats.hd==1&&loaded.stats.errors==0);
        if(city.desc.columns==3){
            CHECK(loaded.stats.lod==1&&loaded.stats.slod==1);
            for(unsigned i=0;i<12;i++)five_city_update(&loaded,(FiveVec3){15,0,-21});
            CHECK(loaded.stats.swaps==2&&loaded.stats.errors==0);
        }
        five_city_shutdown(&loaded);
    }else if(!strcmp(f.name+68,"f5a")){
        const int16_t *pcm;unsigned frames,channels;
        CHECK(five_bundle_pcm(&f,p,size,&pcm,&frames,&channels));
        CHECK(frames&&channels&&(const void *)pcm==p+16);
    }else if(!strcmp(f.kind,"water")){
        FiveWaterConfig c;
        CHECK(five_bundle_water(&f,p,size,&c)&&c.columns==2&&c.rows==2);
    }else if(!strcmp(f.kind,"lights")){
        FiveLocalLight lights[4];unsigned count;
        CHECK(five_bundle_lights(&f,p,size,lights,&count)&&count==1&&lights[0].radius==3);
    }else if(!strcmp(f.name+68,"f5x")){
        FiveBundleComponent component;
        CHECK(!five_bundle_component(&f,p,size,scratch,2,&component));
        CHECK(five_bundle_component(&f,p,size,scratch,32768,&component));
        CHECK(component.object_bytes>0);
        if(!strcmp(r->task,"invalid_shape")){
            FiveBundleTriangle tri[3];
            FiveBundleCollision col={.triangles=tri,.capacity=3};
            CHECK(!five_bundle_collision(&component,0,&col)&&!col.count);
            return 0;
        }
        if(!strcmp(r->task,"invalid_shader")){
            FiveSurfaceVertex v[3];uint16_t ix[3];uint32_t pixels[4];
            FiveBundleWorkspace w={v,ix,3,pixels,4};
            FiveBundleSurface s={0};
            CHECK(!five_bundle_surface(&component,0,0,0,&w,&s)&&!tracked);
            return 0;
        }
        if(!strcmp(f.kind,"scene")||!strcmp(f.kind,"collision")){
            FiveBundleTriangle tri[3];
            FiveBundleCollision col={.triangles=tri};
            CHECK(!five_bundle_collision(&component,0,&col));
            col.capacity=3;
            CHECK(!five_bundle_collision(&component,1,&col));
            CHECK(five_bundle_collision(&component,0,&col)&&col.count==1);
            float h;unsigned face,mat;
            CHECK(five_bundle_support(&col,.5f,1,5,&h,&face,&mat));
            CHECK(h==3.5f&&mat==7&&face==0);
            CHECK(!five_bundle_support(&col,.5f,1,3,&h,&face,&mat));
            CHECK(!five_bundle_support(&col,2,0,6,&h,&face,&mat));
            tri[1]=tri[0];tri[1].material=8;tri[1].face=1;
            for(unsigned i=0;i<3;i++)tri[1].p[i].y+=2;
            col.count=2;
            CHECK(five_bundle_support(&col,.5f,1,6,&h,&face,&mat)&&h==5.5f&&mat==8);
            CHECK(five_bundle_support(&col,.5f,1,4,&h,&face,&mat)&&h==3.5f&&mat==7);
        }
        if(!strcmp(f.kind,"scene")){
            FiveSurfaceVertex v[3];uint16_t ix[3];uint32_t pixels[4];
            FiveBundleWorkspace w={v,ix,2,pixels,4};
            FiveBundleSurface surface={0};
            CHECK(!five_bundle_surface(&component,0,0,0,&w,&surface));
            w.capacity=3;fail_mesh=1;
            CHECK(!five_bundle_surface(&component,0,0,0,&w,&surface)&&!tracked);
            fail_mesh=0;
            for(unsigned tier=0;tier<3;tier++){
                CHECK(five_bundle_surface(&component,0,tier,0,&w,&surface));
                CHECK(tracked==3&&pixels[0]==0xff1e140a);
                five_bundle_surface_release(&surface);
                CHECK(!tracked&&!surface.mesh);
            }
            CHECK(!five_bundle_surface(&component,0,1,1,&w,&surface));
            return stream_test(&component,w,!strcmp(r->task,"tiles"));
        }
    }
    return 0;
}
