/* Camera-relative diagnostic fixtures, separate from the streamed city. */
enum { ACTORS=16, JOINTS=10, CARDS=32, RINGS=8, SIDES=12 };
static FiveMesh actor_mesh,card_mesh;
static FiveMaterial glass,cutout;
static FiveTexture leaves;
static FiveBone bones[ACTORS][JOINTS];
static FiveMat4 actors[ACTORS],cards[CARDS];
static const float limbs[JOINTS][4]={
    {0,1.2f,.25f,.37f},{0,1.73f,.17f,.19f},
    {-.32f,1.27f,.09f,.24f},{.32f,1.27f,.09f,.24f},
    {-.35f,.92f,.08f,.21f},{.35f,.92f,.08f,.21f},
    {-.14f,.68f,.12f,.28f},{.14f,.68f,.12f,.28f},
    {-.14f,.24f,.09f,.25f},{.14f,.24f,.09f,.25f}
};
static int extra_load(void){
    if(extras&1){
        FiveSurfaceVertex v[]={{-1,0,0,0,0,1,0,0},{1,0,0,0,0,1,1,0},
            {1,2,0,0,0,1,1,1},{-1,2,0,0,0,1,0,1}};
        uint16_t ix[]={0,1,2,0,2,3};
        card_mesh=five_surface_create(v,4,ix,6);
        for(unsigned y=0;y<256;y++)for(unsigned x=0;x<256;x++)
            pixels[y*256+x]=((x/8+y/8)%3?0xff000000u:0)|0x00489858;
        leaves=five_texture_rgba(256,256,pixels);
        cutout=five_material_create(&(FiveMaterialDesc){.texture=leaves,.tint={1,1,1,1},.alpha_cutoff=.5f,.double_sided=1});
        glass=five_material_create(&(FiveMaterialDesc){.texture=patterns[0],.tint={.5f,.8f,1,.35f},.transparent=1,.double_sided=1});
        if(!leaves||!glass||!cutout||!card_mesh)return 0;
    }
    if(extras&2){
        unsigned count=JOINTS*(RINGS+1)*(SIDES+1),j=0,k=0;
        FiveGpuSkinVertex *v=calloc(count,sizeof *v);
        uint16_t *ix=malloc(JOINTS*RINGS*SIDES*6*sizeof *ix);
        if(!v||!ix){free(v);free(ix);return 0;}
        for(unsigned b=0;b<JOINTS;b++)for(unsigned y=0;y<=RINGS;y++)for(unsigned x=0;x<=SIDES;x++){
            float u=(float)x/SIDES,w=(float)y/RINGS,a=u*6.2831853f,h=(w-.5f)*3.14159265f;
            float nx=cosf(a)*cosf(h),ny=sinf(h),nz=sinf(a)*cosf(h);
            const float *l=limbs[b];
            v[k]=(FiveGpuSkinVertex){.vertex={l[0]+nx*l[2],l[1]+ny*l[3],nz*l[2],nx,ny,nz,u,w},
                .weight={1,0,0,0},.joint={b,0,0,0}};
            if(x<SIDES&&y<RINGS){
                ix[j++]=k;ix[j++]=k+SIDES+1;ix[j++]=k+1;
                ix[j++]=k+1;ix[j++]=k+SIDES+1;ix[j++]=k+SIDES+2;
            }
            k++;
        }
        actor_mesh=five_skin_mesh_create(v,count,ix,j,JOINTS);
        free(v);free(ix);
        if(!actor_mesh)return 0;
    }
    return 1;
}
static FiveMat4 fixture(float right,float depth,float height){
    FiveMat4 m=five_translation((FiveVec3){eye.x+.762f*depth+.648f*right,eye.y-.476f*depth+height,eye.z-.648f*depth+.762f*right});
    m.m[0]=.648f;m.m[2]=.762f;m.m[8]=-.762f;m.m[10]=.648f;
    return m;
}
static void extra_update(float t){
    if(extras&1)for(unsigned i=0;i<CARDS;i++)
        cards[i]=fixture(((int)(i%8)-3.5f)*1.65f,14-(i/8)*1.4f,(i<16?1.4f:1.2f)+(i%16/8)*.65f);
    if(extras&2)for(unsigned i=0;i<ACTORS;i++){
        actors[i]=fixture(((int)(i%8)-3.5f)*1.55f,12-(i/8)*3,-2.4f-(i/8)*1.3f);
        float step=sinf(t*6+i);
        for(unsigned b=0;b<JOINTS;b++){
            float a=b<2?0:step*(b%2?1:-1)*(b<6?.38f:-.38f),s=sinf(a),c=cosf(a);
            float pivot=b<6?1.47f:.91f;
            bones[i][b]=(FiveBone){{1,0,0,0,0,c,-s,pivot*(1-c),0,s,c,-pivot*s}};
        }
    }
}
static int extra_draw(const FiveStats *st){
    unsigned calls=target_calls,tris=budget;
    if(extras&2){
        for(unsigned i=0;i<ACTORS;i++)five_skin_mesh_draw(actor_mesh,palette[i],actors+i,&vp,bones[i],JOINTS);
        calls+=ACTORS;tris+=ACTORS*JOINTS*RINGS*SIDES*2;
    }
    if(extras&1){
        for(unsigned i=0;i<CARDS;i++)five_surface_draw(card_mesh,i<CARDS/2?cutout:glass,cards+i,&vp);
        calls+=CARDS;tris+=CARDS*2;
    }
    return st->draw_calls==calls&&st->triangles==tris;
}
static void extra_unload(void){
    if(actor_mesh)five_mesh_destroy(actor_mesh);
    if(card_mesh)five_mesh_destroy(card_mesh);
    if(glass)five_material_destroy(glass);
    if(cutout)five_material_destroy(cutout);
    if(leaves)five_texture_destroy(leaves);
}
