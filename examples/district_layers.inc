/* LAB1 inspection fixture. The city streams normally, probes stay camera-relative. */
#include <string.h>
typedef struct {
    unsigned bit,nv,ni,bones,frames,w,h,dxt,bytes,count;
    float emission,cutoff;
} ProbeHeader;
typedef struct {
    ProbeHeader h;
    FiveMesh mesh;
    FiveMaterial material;
    FiveTexture texture;
    const FiveBone *clip;
    const float *places;
} Probe;
static Probe probes[5];
static unsigned char probe_data[DISTRICT_LAYERS] __attribute__((aligned(16)));
static unsigned probe_offset,expected_calls,expected_triangles;

#ifdef DISTRICT_DYNAMIC
#include "district_dynamic.inc"
#endif
static const void *probe_take(unsigned bytes){
    if(bytes>sizeof probe_data-probe_offset)return NULL;
    probe_offset+=bytes;
    return probe_data+probe_offset-bytes;
}
static int layers_load(void){
    char path[128];
    snprintf(path,sizeof path,"app0:/%s",file.name);
    FILE *fp=fopen(path,"rb");
    if(!fp)return 0;
    size_t n=fread(probe_data,1,sizeof probe_data,fp);
#ifdef DISTRICT_DYNAMIC
    pages=fp;
    if(layer_mask!=31)return 0;
#else
    fclose(fp);
#endif
    if(n!=sizeof probe_data||memcmp(probe_data,"LAB1",4)||layer_mask>31)return 0;
    probe_offset=4;
    const unsigned bits[]={1,2,16,8,4};
    for(unsigned i=0;i<5;i++){
        Probe *p=&probes[i];
        const void *header=probe_take(sizeof p->h);
        if(!header)return 0;
        memcpy(&p->h,header,sizeof p->h);
        ProbeHeader h=p->h;
        if(h.bit!=bits[i]||!h.nv||h.nv>65535||!h.ni||h.ni>65535||h.ni%6||
           h.bones!=(h.bit==8?6u:0u)||h.frames!=(h.bones?25u:0u)||
           h.w!=128||h.h!=128||(h.dxt!=1&&h.dxt!=5)||h.bytes!=(h.dxt==1?8192u:16384u)||
           !h.count||h.count>128)return 0;
        const void *bc=probe_take(h.bytes);
        const void *vb=probe_take(h.nv*(h.bones?sizeof(FiveGpuSkinVertex):sizeof(FiveSurfaceVertex)));
        const uint16_t *ib=probe_take(h.ni*2);
        p->clip=probe_take(h.frames*h.bones*sizeof(FiveBone));
        p->places=probe_take(h.count*16);
        if(!bc||!vb||!ib||!p->clip||!p->places)return 0;
        if(!(layer_mask&h.bit))continue;
        p->texture=five_texture_bc(h.w,h.h,h.dxt,bc,h.bytes);
        if(!p->texture)return 0;
        p->material=five_material_create(&(FiveMaterialDesc){.texture=p->texture,.tint={1,1,1,1},
            .transparent=h.bit==4,.double_sided=1,.emission=h.emission,.alpha_cutoff=h.cutoff});
        p->mesh=h.bones?five_skin_mesh_create(vb,h.nv,ib,h.ni,h.bones):five_surface_create(vb,h.nv,ib,h.ni);
        if(!p->mesh||!p->material)return 0;
        expected_calls+=h.count;
        expected_triangles+=h.count*(h.ni/3);
    }
    return probe_offset==sizeof probe_data;
}
static void layers_draw(void){
    const FiveStats *st=five_stats();
    unsigned calls=st->draw_calls,tris=st->triangles;
#ifdef DISTRICT_DYNAMIC
    dynamic_draw();
#else
    for(unsigned i=0;i<5;i++){
        Probe *p=&probes[i];
        if(!p->mesh)continue;
        FiveBone pose[6];
        if(p->h.bones&&!five_clip_sample(p->clip,p->h.frames,p->h.bones,
            (sceKernelGetProcessTimeWide()%1000000)*.000001f,24,1,pose)){layer_errors++;continue;}
        for(unsigned j=0;j<p->h.count;j++){
            const float *v=p->places+4*j;
            float right=v[0],depth=v[1],height=v[2],s=v[3];
            FiveMat4 m=five_translation((FiveVec3){eye.x+.762f*depth+.648f*right,
                eye.y-.476f*depth+height,eye.z-.648f*depth+.762f*right});
            m.m[0]=.648f*s;m.m[2]=.762f*s;m.m[5]=s;m.m[8]=-.762f*s;m.m[10]=.648f*s;
            if(p->h.bones)five_skin_mesh_draw(p->mesh,p->material,&m,&vp,pose,p->h.bones);
            else five_surface_draw(p->mesh,p->material,&m,&vp);
        }
    }
#endif
    layer_calls=st->draw_calls-calls;
    layer_triangles=st->triangles-tris;
    if(layer_calls!=expected_calls||layer_triangles!=expected_triangles)layer_errors++;
}
static void layers_unload(void){
#ifdef DISTRICT_DYNAMIC
    if(pages)fclose(pages);
#endif
    for(unsigned i=0;i<5;i++){
        Probe *p=&probes[i];
        if(p->mesh)five_mesh_destroy(p->mesh);
        if(p->material)five_material_destroy(p->material);
        if(p->texture)five_texture_destroy(p->texture);
    }
}
