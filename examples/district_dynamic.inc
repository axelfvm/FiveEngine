/* World-space placement pages are read only when the corresponding cell is live. */
typedef struct {float x,z,size,phase;} Placement;
typedef struct {unsigned key,live;Placement items[64];} DynamicCell;
static DynamicCell cells[49];
static FILE *pages;
static unsigned stage,reads,drops,active,poses,skin_total,tele_frames,tele_us,settle_us,jumps;
static unsigned drawn[5],last_jump;
static uint64_t jumped;
static float clock_s;
static FiveVec3 target;
static float route(float t,FiveVec3 *focus){
    clock_s=t;
    float x=1594,z=1200,v=0;
    if(t<7)stage=0;
    else if(t<16){stage=1;v=5/3.6f;x+=v*(t-7);}
    else if(t<26){stage=2;v=60/3.6f;x=1606.5f+v*(t-16);}
    else if(t<36){stage=3;v=50;x=1773.1667f+v*(t-26);}
    else if(t<50){stage=4;v=100;x=2273.1667f+v*(t-36);}
    else if(t<58){stage=5;x=3673.1667f;}
    else if(t<70){stage=6;v=-100;x=3673.1667f+v*(t-58);}
    else if(t<82){
        stage=7;
        unsigned jump=1+(unsigned)((t-70)/4);
        x=jump==1?4150:jump==2?1050:2000;
        z=jump==1?1750:jump==2?1050:1200;
        if(last_jump!=jump){last_jump=jump;jumps++;jumped=last;}
    }else{
        stage=8;
        float u=fmodf(t-82,20);
        v=t>=162?0:u<10?100:-100;
        x=2000+(v?100*(10-fabsf(u-10)):0);
    }
    *focus=(FiveVec3){x,0,z};
    eye=(FiveVec3){x-100,130,z+115};
    target=(FiveVec3){x+90,24,z-70};
    if(stage<=2){
        eye=(FiveVec3){x,3,z};
        target=(FiveVec3){x+80,6,z+1};
    }else if(stage==5){
        eye=(FiveVec3){x,140,z};
        target=(FiveVec3){x+200*cosf(t*4),10,z+200*sinf(t*4)};
    }else if(stage==6){
        eye=(FiveVec3){x,470,z};
        target=(FiveVec3){x-130,0,z};
    }
    return v;
}
static void placements_update(void){
    active=0;
    for(unsigned i=0;i<49;i++){
        FiveBundleSlot *s=&stream.slots[i];
        DynamicCell *c=&cells[i];
        if(c->live&&(!s->live||s->key!=c->key||!s->count)){drops++;c->live=0;}
        if(!c->live&&s->live&&s->count){
            if(s->key>=91||fseek(pages,DISTRICT_LAYERS+s->key*1024,SEEK_SET)||
               fread(c->items,1,1024,pages)!=1024){layer_errors++;continue;}
            c->live=1;c->key=s->key;reads++;
        }
        active+=c->live;
    }
}
typedef struct {const Placement *item;float d;} Window;
static Window windows[49*8];
static void instance(unsigned k,const Placement *a){
    Probe *p=&probes[k];
    float s=a->size;
    FiveMat4 m=five_translation((FiveVec3){a->x,k==0?8:0,a->z});
    m.m[0]=m.m[5]=m.m[10]=s;
    if(k==0||k==4){m.m[0]=m.m[10]=0;m.m[2]=s;m.m[8]=-s;}
    if(p->h.bones){
        FiveBone pose[6];
        if(!five_clip_sample(p->clip,p->h.frames,p->h.bones,
           clock_s*(.8f+.4f*a->phase)+a->phase,24,1,pose)){layer_errors++;return;}
        five_skin_mesh_draw(p->mesh,p->material,&m,&vp,pose,p->h.bones);
        poses++;skin_total++;
    }else five_surface_draw(p->mesh,p->material,&m,&vp);
    expected_calls++;expected_triangles+=p->h.ni/3;drawn[k]++;
}
static void dynamic_draw(void){
    unsigned bounds[]={0,12,28,48,56,64},nw=0;
    expected_calls=expected_triangles=poses=0;
    for(unsigned k=0;k<5;k++){
        drawn[k]=0;
        for(unsigned i=0;i<49;i++){
            if(!cells[i].live)continue;
            unsigned tier=stream.slots[i].tier;
            unsigned stride=tier==0?1:tier==1?2:4;
            if(k==3&&tier==2)continue;
            for(unsigned j=bounds[k];j<bounds[k+1];j+=stride){
                const Placement *a=cells[i].items+j;
                float dx=a->x-eye.x,dz=a->z-eye.z,d=dx*dx+dz*dz;
                float r=a->size,y=k==0?8:0;
                if(d>1000000||!five_bounds_visible((FiveBounds){{a->x-r,y,a->z-r},{a->x+r,y+r,a->z+r}},&vp))continue;
                if(k==4){
                    unsigned q=nw++;
                    while(q&&windows[q-1].d<d){windows[q]=windows[q-1];q--;}
                    windows[q]=(Window){a,d};
                }else instance(k,a);
            }
        }
    }
    for(unsigned i=0;i<nw;i++)instance(4,windows[i].item);
}
