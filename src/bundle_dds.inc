/* Only pin chunks intersecting the header or chosen mip. A block can
 * straddle chunk boundaries, even when deduplication reordered the file. */
typedef struct {
    const unsigned char *data[FIVE_BUNDLE_READS];
    unsigned start[FIVE_BUNDLE_READS],size[FIVE_BUNDLE_READS],count,current;
} DdsSlices;
static const unsigned char *dds_at(DdsSlices *s,unsigned off,unsigned bytes,unsigned char *tmp){
    unsigned copied=0;
    while(copied<bytes){
        while(s->current<s->count&&off>=s->start[s->current]+s->size[s->current])s->current++;
        unsigned i=s->current;
        if(i==s->count||off<s->start[i])return NULL;
        unsigned local=off-s->start[i],available=s->size[i]-local;
        if(!copied&&bytes<=available)return s->data[i]+local;
        unsigned take=available<bytes-copied?available:bytes-copied;
        memcpy(tmp+copied,s->data[i]+local,take);off+=take;copied+=take;
    }
    return tmp;
}
static unsigned rgb565(unsigned v){
    unsigned r=v>>11,g=(v>>5)&63,b=v&31;
    return ((r<<3)|(r>>2))|(((g<<2)|(g>>4))<<8)|(((b<<3)|(b>>2))<<16);
}
static unsigned blend_rgb(unsigned a,unsigned b,unsigned wa,unsigned wb){
    unsigned out=0;
    for(unsigned i=0;i<24;i+=8)
        out|=((((a>>i)&255)*wa+((b>>i)&255)*wb)/(wa+wb))<<i;
    return out;
}
static int opaque_block(const unsigned char *p,unsigned code,uint32_t *dst,unsigned stride,
                        unsigned width,unsigned height){
    const unsigned char *rgb=code==1?p:p+8;
    unsigned a=rgb[0]+256u*rgb[1],b=rgb[2]+256u*rgb[3],selector=word(rgb+4);
    unsigned colors[4]={rgb565(a),rgb565(b)};
    int cut=code==1&&a<=b;
    colors[2]=blend_rgb(colors[0],colors[1],cut?1:2,1);
    colors[3]=blend_rgb(colors[0],colors[1],1,2);
    uint64_t alpha=0;
    if(code==5)for(unsigned i=0;i<6;i++)alpha|=(uint64_t)p[2+i]<<(8*i);
    for(unsigned y=0;y<height;y++)for(unsigned x=0;x<width;x++){
        unsigned i=y*4+x,k=(selector>>(2*i))&3;
        if(cut&&k==3)return 0;
        if(code==3&&((p[i/2]>>(4*(i%2)))&15)!=15)return 0;
        if(code==5){
            unsigned v=(alpha>>(3*i))&7;
            if(v<2){if(p[v]!=255)return 0;}
            else if(!(p[0]<=p[1]&&(v==7||(v<6&&p[0]==255))))return 0;
        }
        dst[y*stride+x]=colors[k]|0xff000000u;
    }
    return 1;
}
static int decode_dds(const FiveBundleComponent *c,unsigned texture,unsigned level,unsigned mip,
                      unsigned id,const FiveBundleWorkspace *w,unsigned *width,unsigned *height,unsigned *native,
                      unsigned gather_to,unsigned *levels){
    const Doc *b=&c->footer;
    unsigned chunks=group(b,lookup(b,texture,"dds",0),"bytes"),n=0,from=128,to=UINT32_MAX;
    unsigned fields_id=fields(b,level,"Level",4),mw=0,mh=0;
    if(level&&(!fields_id||!number(b,item(b,fields_id,0),&mw)||!number(b,item(b,fields_id,1),&mh)||
       !number(b,item(b,fields_id,2),&from)||!number(b,item(b,fields_id,3),&to)||from<128||from>=to))return 0;
    /* Native BC chains also need the following levels, contiguous after this one. */
    unsigned limit=gather_to>to?gather_to:to;*levels=1;
    DdsSlices s={0};
    FOR_CHILD(b,chunks,i){
        char part[65];unsigned offset,bytes;
        if(!hash(b,i)||!string(b,i,part,sizeof part))return 0;
        unsigned pair=get(b,1,part);
        if(!pair||!number(b,pair+1,&offset)||!number(b,pair+2,&bytes)||bytes>UINT32_MAX-n)return 0;
        if(n<128||(n<limit&&n+bytes>from)){
            if(s.count==FIVE_BUNDLE_READS)return 0;
            s.start[s.count]=n;s.size[s.count]=bytes;
            s.data[s.count++]=range_bytes(c,offset,bytes,0,i);
        }
        n+=bytes;
    }
    for(unsigned i=0;i<s.count;i++)if(!s.data[i])return 0;
    if(!item(b,chunks,1)&&!same(b,item(b,chunks,0),id))return 0;
    unsigned char tmp[128];
    const unsigned char *p=dds_at(&s,0,128,tmp);
    if(!p||memcmp(p,"DDS ",4)||word(p+4)!=124||word(p+76)!=32||word(p+112)||word(p+24)>1)return 0;
    unsigned h=word(p+12),x=word(p+16),count=word(p+28),code=0;
    if(!x||!h||x>8192||h>8192||count>14)return 0;
    if(!count)count=1;
    unsigned red=word(p+92),blue=word(p+100);
    if(word(p+80)&4){
        if(memcmp(p+84,"DXT",3)||(p[87]!='1'&&p[87]!='3'&&p[87]!='5'))return 0;
        code=p[87]-'0';
    }else if(word(p+80)!=65||word(p+84)||word(p+88)!=32||word(p+96)!=0xff00||
       word(p+104)!=0xff000000||((word(p+8)&8)&&word(p+20)!=4*x)||
       !((red==255&&blue==0xff0000)||(blue==255&&red==0xff0000)))return 0;
    unsigned pos=128,block=code==1?8:16;
    if(mip>=count)return 0;
    for(unsigned i=0;i<count;i++){
        unsigned bytes=code?((x+3)/4)*((h+3)/4)*block:x*h*4;
        if(i==mip){
            if(level&&(from!=pos||to!=pos+bytes||mw!=x||mh!=h))return 0;
            *width=x;*height=h;
        }
        if(x==1&&h==1&&i+1<count)return 0;
        pos+=bytes;x=x>1?x/2:1;h=h>1?h/2:1;
    }
    x=*width;h=*height;
    if(pos!=n||x>2048||h>2048||x*h>w->pixel_capacity)return 0;
    if(code&&c->owner&&c->owner->grid.native_bc&&x>=4&&h>=4&&!(x&(x-1))&&!(h&(h-1))){
        unsigned char *dst=(unsigned char *)w->pixels;
        unsigned length=(x/4)*(h/4)*block,chain=1,lx=x/2,lh=h/2,end=limit<n?limit:n;
        while(mip+chain<count&&lx>=16&&lh>=16&&from+length+(lx/4)*(lh/4)*block<=end){
            length+=(lx/4)*(lh/4)*block;chain++;lx/=2;lh/=2;
        }
        *levels=chain;
        for(unsigned off=0;off<length;off+=block){
            p=dds_at(&s,from+off,block,tmp);
            uint32_t check[16];
            if(!p||!opaque_block(p,code,check,4,4,4))return 0;
            memcpy(dst+off,p,block);
        }
        *native=code;
        return 1;
    }
    if(code){
        for(unsigned y=0;y<h;y+=4)for(unsigned col=0;col<x;col+=4){
            p=dds_at(&s,from,block,tmp);from+=block;
            if(!p||!opaque_block(p,code,w->pixels+y*x+col,x,x-col<4?x-col:4,h-y<4?h-y:4))return 0;
        }
    }else for(unsigned i=0;i<x*h;i++){
        p=dds_at(&s,from+4*i,4,tmp);
        if(!p)return 0;
        unsigned color=word(p);
        if((color>>24)!=255)return 0;
        w->pixels[i]=red==255?color:(color&0xff00ff00)|((color&255)<<16)|((color>>16)&255);
    }
    return 1;
}
