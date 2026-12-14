/* Optional LDR composition. This file is included in five_vita.c. */
static vita2d_texture *post_ldr;
static SceGxmVertexProgram *post_vertex;
static SceGxmFragmentProgram *post_fragment;
static SceGxmShaderPatcherId post_ids[2];
static unsigned post_registered;
static const SceGxmProgramParameter *post_matrix,*post_pixel;
static FivePostStats post_counters;
static void (*post_overlay)(void *);
static void *post_overlay_user;

static void post_release_target(void *ptr,int unused){(void)unused;vita2d_free_texture(ptr);}
static void post_close_programs(void){
    SceGxmShaderPatcher *p=vita2d_get_shader_patcher();
    if(post_fragment)sceGxmShaderPatcherReleaseFragmentProgram(p,post_fragment);
    if(post_vertex)sceGxmShaderPatcherReleaseVertexProgram(p,post_vertex);
    post_fragment=NULL;post_vertex=NULL;
    while(post_registered)sceGxmShaderPatcherUnregisterProgram(p,post_ids[--post_registered]);
}
static int post_open(void){
    if(post_vertex&&post_fragment)return 1;
    SceGxmShaderPatcher *p=vita2d_get_shader_patcher();
    const SceGxmProgram *v=(const void*)five_fullscreen_v,*f=(const void*)post_fxaa_f;
    if(sceGxmShaderPatcherRegisterProgram(p,v,post_ids)<0)return 0;
    post_registered=1;
    if(sceGxmShaderPatcherRegisterProgram(p,f,post_ids+1)<0)goto fail;
    post_registered=2;
    const SceGxmProgramParameter *pos=sceGxmProgramFindParameterByName(v,"aPosition"),*uv=sceGxmProgramFindParameterByName(v,"aTexcoord");
    post_matrix=sceGxmProgramFindParameterByName(v,"wvp");post_pixel=sceGxmProgramFindParameterByName(f,"pixel");
    if(!pos||!uv||!post_matrix||!post_pixel)goto fail;
    SceGxmVertexAttribute attribs[2]={{0,0,SCE_GXM_ATTRIBUTE_FORMAT_F32,3,sceGxmProgramParameterGetResourceIndex(pos)},
                                      {0,12,SCE_GXM_ATTRIBUTE_FORMAT_F32,2,sceGxmProgramParameterGetResourceIndex(uv)}};
    SceGxmVertexStream stream={20,SCE_GXM_INDEX_SOURCE_INDEX_16BIT};
    if(sceGxmShaderPatcherCreateVertexProgram(p,post_ids[0],attribs,2,&stream,1,&post_vertex)<0||
       sceGxmShaderPatcherCreateFragmentProgram(p,post_ids[1],SCE_GXM_OUTPUT_REGISTER_FORMAT_UCHAR4,SCE_GXM_MULTISAMPLE_NONE,NULL,v,&post_fragment)<0)goto fail;
    return 1;
fail:
    post_close_programs();return 0;
}
static int post_ldr_open(void){
    if(!post_ldr)post_ldr=vita2d_create_empty_texture_rendertarget(960,544,SCE_GXM_TEXTURE_FORMAT_A8B8G8R8);
    return post_ldr!=NULL;
}
static vita2d_texture *post_target(void){
    if(post_counters.mode==FIVE_POST_DIRECT)return NULL;
    if(post_ldr_open())return post_ldr;
    post_counters.errors++;post_counters.fallback_frames++;post_counters.mode=FIVE_POST_DIRECT;
    return NULL;
}
int five_post_mode(FivePostMode mode){
    if(!initialized||drawing||(mode!=FIVE_POST_DIRECT&&mode!=FIVE_POST_COPY&&mode!=FIVE_POST_FXAA))return 0;
    if(mode==FIVE_POST_FXAA&&!post_open()){post_counters.errors++;return 0;}
    if(mode!=FIVE_POST_DIRECT&&!hdr_begin_target()&&!post_ldr_open()){post_counters.errors++;return 0;}
    if(mode==FIVE_POST_DIRECT&&post_ldr){frame_retire(post_ldr,0,post_release_target);post_ldr=NULL;}
    post_counters.mode=mode;return 1;
}
int five_post_overlay(void (*draw)(void *),void *user){
    if(!initialized||drawing)return 0;
    post_overlay=draw;post_overlay_user=draw?user:NULL;return 1;
}
FivePostStats five_post_stats(void){return post_counters;}

static void post_screen_state(void){
    SceGxmContext *ctx=vita2d_get_context();
    sceGxmSetDefaultRegionClipAndViewport(ctx,959,543);
    sceGxmSetCullMode(ctx,SCE_GXM_CULL_NONE);
    sceGxmSetFrontDepthFunc(ctx,SCE_GXM_DEPTH_FUNC_ALWAYS);sceGxmSetBackDepthFunc(ctx,SCE_GXM_DEPTH_FUNC_ALWAYS);
    sceGxmSetFrontDepthWriteEnable(ctx,SCE_GXM_DEPTH_WRITE_DISABLED);sceGxmSetBackDepthWriteEnable(ctx,SCE_GXM_DEPTH_WRITE_DISABLED);
    sceGxmSetFrontStencilFunc(ctx,SCE_GXM_STENCIL_FUNC_ALWAYS,SCE_GXM_STENCIL_OP_KEEP,SCE_GXM_STENCIL_OP_KEEP,SCE_GXM_STENCIL_OP_KEEP,255,0);
    sceGxmSetBackStencilFunc(ctx,SCE_GXM_STENCIL_FUNC_ALWAYS,SCE_GXM_STENCIL_OP_KEEP,SCE_GXM_STENCIL_OP_KEEP,SCE_GXM_STENCIL_OP_KEEP,255,0);
}
static int post_render_fxaa(vita2d_texture *source,unsigned width,unsigned height){
    if(!post_vertex||!post_fragment||!width||!height)return 0;
    typedef struct {float x,y,z,u,v;} PostVertex;
    PostVertex *vertex=vita2d_pool_memalign(3*sizeof *vertex,16);
    uint16_t *indices=vita2d_pool_memalign(3*sizeof *indices,4);
    void *vu=frame_uniforms_allocate(sceGxmProgramGetDefaultUniformBufferSize((const void*)five_fullscreen_v));
    void *fu=frame_uniforms_allocate(sceGxmProgramGetDefaultUniformBufferSize((const void*)post_fxaa_f));
    if(!vertex||!indices||!vu||!fu)return 0;
    const PostVertex tri[]={{-1,1,.5f,0,0},{3,1,.5f,2,0},{-1,-3,.5f,0,2}};
    memcpy(vertex,tri,sizeof tri);indices[0]=0;indices[1]=1;indices[2]=2;
    const FiveMat4 identity=five_identity();const float delta[]={1.f/width,1.f/height};
    SceGxmTexture texture=source->gxm_tex;
    sceGxmTextureSetMinFilter(&texture,SCE_GXM_TEXTURE_FILTER_LINEAR);
    sceGxmTextureSetMagFilter(&texture,SCE_GXM_TEXTURE_FILTER_LINEAR);
    sceGxmTextureSetUAddrMode(&texture,SCE_GXM_TEXTURE_ADDR_CLAMP);sceGxmTextureSetVAddrMode(&texture,SCE_GXM_TEXTURE_ADDR_CLAMP);
    SceGxmContext *ctx=vita2d_get_context();
    sceGxmSetVertexProgram(ctx,post_vertex);sceGxmSetFragmentProgram(ctx,post_fragment);
    return sceGxmSetVertexDefaultUniformBuffer(ctx,vu)>=0&&sceGxmSetFragmentDefaultUniformBuffer(ctx,fu)>=0&&
        sceGxmSetUniformDataF(vu,post_matrix,0,16,identity.m)>=0&&sceGxmSetUniformDataF(fu,post_pixel,0,2,delta)>=0&&
        sceGxmSetFragmentTexture(ctx,0,&texture)>=0&&sceGxmSetVertexStream(ctx,0,vertex)>=0&&
        sceGxmDraw(ctx,SCE_GXM_PRIMITIVE_TRIANGLES,SCE_GXM_INDEX_FORMAT_U16,indices,3)>=0;
}
static void post_present(vita2d_texture *source){
    if(!source){post_counters.errors++;post_counters.fallback_frames++;vita2d_clear_screen();return;}
    const unsigned w=vita2d_texture_get_width(source),h=vita2d_texture_get_height(source);
    if(!w||!h){post_counters.errors++;post_counters.fallback_frames++;vita2d_clear_screen();return;}
    uint64_t before=sceKernelGetProcessTimeWide();
    if(post_counters.mode==FIVE_POST_FXAA&&post_render_fxaa(source,w,h)){
        post_counters.fxaa_frames++;stats.draw_calls++;stats.triangles++;
    }else{
        if(post_counters.mode==FIVE_POST_FXAA){post_counters.errors++;post_counters.fallback_frames++;}
        vita2d_draw_texture_scale(source,0,0,960.f/w,544.f/h);
        post_counters.copy_frames++;
        /* The existing HDR copy was outside application draw counters. */
        if(post_counters.mode!=FIVE_POST_DIRECT){stats.draw_calls++;stats.triangles+=2;}
    }
    post_counters.present_submit_us=(unsigned)(sceKernelGetProcessTimeWide()-before);
}
static void post_shutdown(void){
    if(post_ldr){vita2d_free_texture(post_ldr);post_ldr=NULL;}
    post_close_programs();post_overlay=NULL;post_overlay_user=NULL;post_counters=(FivePostStats){0};
}
