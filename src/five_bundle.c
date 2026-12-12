#include "five_bundle.h"
#include "internal/bundle_hash.h"
#include "internal/environment.h"
#include <math.h>
#include <stdlib.h>

/* Compact JSON produced by the publisher. Token zero is the root. A
 * subtree ends at next, so unrelated metadata needs no extra traversal. */
typedef FiveBundle Doc;
typedef FiveBundleToken Token;
static int digit(char c){return c>='0'&&c<='9';}
static int hexchar(char c){return digit(c)||(c>='a'&&c<='f');}
static int parse(Doc *b,unsigned *pos,unsigned n,unsigned depth){
    unsigned i=*pos;
    if(depth>40||i>=n||b->count>=b->capacity)return 0;
    Token *t=b->tokens+b->count++;
    const char *s=b->json;
    t->start=i;
    char c=s[i++];
    if(c=='{'||c=='['){
        char end=c=='{'?'}':']';
        if(i<n&&s[i]!=end)for(;;){
            if(c=='{'&&(i>=n||s[i]!='"'||!parse(b,&i,n,depth+1)||i>=n||s[i++]!=':'))return 0;
            if(!parse(b,&i,n,depth+1)||i>=n)return 0;
            if(s[i]!=',')break;
            i++;
        }
        if(i>=n||s[i++]!=end)return 0;
    }else if(c=='"'){
        while(i<n&&s[i]!='"'){
            if((unsigned char)s[i]<32)return 0;
            if(s[i++]=='\\'){
                if(i>=n)return 0;
                char esc=s[i++];
                if(esc=='u'){
                    for(int j=0;j<4;j++)if(i>=n||!hexchar(s[i++]))return 0;
                }else if(!esc||!strchr("\"\\/bfnrt",esc))return 0;
            }
        }
        if(i>=n)return 0;
        i++;
    }else if(c=='t'||c=='f'||c=='n'){
        const char *word=c=='t'?"rue":c=='f'?"alse":"ull";
        while(*word)if(i>=n||s[i++]!=*word++)return 0;
    }else{
        if(c=='-'){if(i>=n)return 0;c=s[i++];}
        if(!digit(c))return 0;
        if(c!='0')while(i<n&&digit(s[i]))i++;
        if(i<n&&s[i]=='.'){
            if(++i>=n||!digit(s[i]))return 0;
            while(i<n&&digit(s[i]))i++;
        }
        if(i<n&&(s[i]=='e'||s[i]=='E')){
            i++;
            if(i<n&&(s[i]=='+'||s[i]=='-'))i++;
            if(i>=n||!digit(s[i]))return 0;
            while(i<n&&digit(s[i]))i++;
        }
    }
    t->end=*pos=i;t->next=b->count;
    return 1;
}
static const char *ptr(const Doc *b,unsigned i){return b->json+b->tokens[i].start;}
static unsigned len(const Doc *b,unsigned i){return b->tokens[i].end-b->tokens[i].start;}
static int eq(const Doc *b,unsigned i,const char *s){
    return *ptr(b,i)=='"'&&len(b,i)==strlen(s)+2&&!memcmp(ptr(b,i)+1,s,len(b,i)-2);
}
static int same(const Doc *b,unsigned i,unsigned j){
    return len(b,i)==len(b,j)&&!memcmp(ptr(b,i),ptr(b,j),len(b,i));
}
#define EACH_KEY(b,obj,k) for(unsigned k=(obj)+1;k<(b)->tokens[obj].next;k=(b)->tokens[k+1].next)
static unsigned get(const Doc *b,unsigned obj,const char *name){
    if(*ptr(b,obj)!='{')return 0;
    EACH_KEY(b,obj,k)if(eq(b,k,name))return k+1;
    return 0;
}
static int unique(const Doc *b,unsigned obj){
    if(*ptr(b,obj)!='{')return 0;
    EACH_KEY(b,obj,k){
        if(len(b,k)==2||memchr(ptr(b,k),'\\',len(b,k)))return 0;
        for(unsigned j=obj+1;j<k;j=b->tokens[j+1].next)if(same(b,k,j))return 0;
    }
    return 1;
}
static int string(const Doc *b,unsigned i,char *s,unsigned cap){
    if(*ptr(b,i)!='"'||len(b,i)<3||len(b,i)-2>=cap||memchr(ptr(b,i),'\\',len(b,i)))return 0;
    memcpy(s,ptr(b,i)+1,len(b,i)-2);s[len(b,i)-2]=0;return 1;
}
static int hash(const Doc *b,unsigned i){
    if(len(b,i)!=66||*ptr(b,i)!='"')return 0;
    for(unsigned j=1;j<=64;j++)if(!hexchar(ptr(b,i)[j]))return 0;
    return 1;
}
static int number(const Doc *b,unsigned i,unsigned *out){
    unsigned v=0;
    for(unsigned j=0;j<len(b,i);j++){
        char c=ptr(b,i)[j];
        if(!digit(c)||v>(0x7fffffffu-(c-'0'))/10)return 0;
        v=v*10+c-'0';
    }
    *out=v;return 1;
}
static int real(const Doc *b,unsigned i,float *out){
    const char *p=ptr(b,i),*end=p+len(b,i);
    if(end-p>40)return 0;
    int negative=*p=='-';
    p+=negative;
    if(p==end||!digit(*p))return 0;
    double v=0;
    int scale=0,fraction=0;
    while(p<end&&*p!='e'&&*p!='E'){
        if(*p=='.')fraction=1;
        else{v=v*10+(*p-'0');scale-=fraction;}
        p++;
    }
    if(p<end){
        p++;
        int minus=*p=='-';
        if(minus||*p=='+')p++;
        int power=0;
        while(p<end){power=10*power+(*p++-'0');if(power>80)return 0;}
        scale+=minus?-power:power;
    }
    while(scale>0){v*=10;scale--;}
    while(scale<0){v/=10;scale++;}
    *out=(float)(negative?-v:v);return isfinite(*out);
}
static int filename(const char *name){
    if(memcmp(name,"f5_",3)||name[67]!='.'||name[72])return 0;
    for(unsigned j=3;j<67;j++)if(!hexchar(name[j]))return 0;
    const char *ext=name+68;
    return !strcmp(ext,"f5c")||!strcmp(ext,"f5a")||!strcmp(ext,"f5x")||
           !strcmp(ext,"bin")||!strcmp(ext,"sc64")||!strcmp(ext,"json");
}
static int catalog(Doc *b,const char *format,FiveBundleMode mode){
    unsigned seal=get(b,0,"catalog_sha256"),ready=get(b,0,"runtime_ready");
    if(!unique(b,0)||!eq(b,get(b,0,"format"),format)||!eq(b,get(b,0,"publisher"),"pc-five-direct-1")||
       !hash(b,seal)||seal+1!=b->count||b->tokens[seal-1].start<2||
       !digest_matches(b->json,b->tokens[seal-1].start-1,1,ptr(b,seal)+1))return 0;
    b->ready=len(b,ready)==4&&!memcmp(ptr(b,ready),"true",4);
    if(!b->ready&&(mode!=FIVE_BUNDLE_INSPECT||len(b,ready)!=5||memcmp(ptr(b,ready),"false",5)))return 0;
    b->files=get(b,0,"files");b->tasks=get(b,0,"tasks");
    if(!b->files||!b->tasks||!unique(b,b->files)||!unique(b,b->tasks))return 0;
    EACH_KEY(b,b->files,k){
        char name[73]={0};unsigned bytes,h=get(b,k+1,"sha256");
        if(!string(b,k,name,sizeof name)||!filename(name)||!unique(b,k+1)||!hash(b,h)||
           memcmp(name+3,ptr(b,h)+1,64)||!number(b,get(b,k+1,"size"),&bytes))return 0;
    }
    EACH_KEY(b,b->tasks,k){
        unsigned task=k+1,needs=get(b,task,"needs"),files=get(b,task,"files");
        char kind[24];
        if(!unique(b,task)||!string(b,get(b,task,"kind"),kind,sizeof kind)||
           !hash(b,get(b,task,"sha256"))||!needs||!files||!unique(b,needs)||!unique(b,files))return 0;
        EACH_KEY(b,needs,j){
            unsigned parent=0;
            EACH_KEY(b,b->tasks,p)if(p<k&&same(b,p,j)){parent=p+1;break;}
            if(!parent||!same(b,j+1,get(b,parent,"sha256")))return 0;
        }
        EACH_KEY(b,files,j){
            char name[73];
            if(!string(b,j+1,name,sizeof name)||!get(b,b->files,name))return 0;
        }
    }
    return 1;
}
int five_bundle_open(Doc *out,const char *json,size_t bytes,const char *format,
                     FiveBundleMode mode,Token *arena,unsigned capacity){
    if(!out)return 0;
    *out=(Doc){0};
    if(!json||!format||!*format||!arena||bytes>0x7fffffff||
       (mode!=FIVE_BUNDLE_PLAY&&mode!=FIVE_BUNDLE_INSPECT))return 0;
    if(bytes&&json[bytes-1]=='\n')bytes--;
    Doc b={.json=json,.tokens=arena,.capacity=capacity};
    unsigned pos=0;
    if(!parse(&b,&pos,bytes,0)||pos!=bytes||!catalog(&b,format,mode))return 0;
    *out=b;return 1;
}
int five_bundle_file(const Doc *b,const char *task,const char *role,FiveBundleFile *out){
    if(!b||!b->tasks||!task||!role||!out)return 0;
    unsigned t=get(b,b->tasks,task),r=get(b,t,"files");
    FiveBundleFile f={0};
    if(!t||!r||!string(b,get(b,r,role),f.name,sizeof f.name)||
       !string(b,get(b,t,"kind"),f.kind,sizeof f.kind))return 0;
    unsigned info=get(b,b->files,f.name);
    if(!info||!number(b,get(b,info,"size"),&f.bytes))return 0;
    *out=f;return 1;
}
int five_bundle_verify(const FiveBundleFile *f,const void *data,size_t bytes){
    return f&&data&&bytes==f->bytes&&filename(f->name)&&digest_matches(data,bytes,0,f->name+3);
}
int five_bundle_city(const Doc *b,const char *task,FiveBundleCity *out){
    FiveBundleCity city={0};
    if(!out||!five_bundle_file(b,task,"city",&city.file)||strcmp(city.file.kind,"city")||
       strcmp(city.file.name+68,"f5c"))return 0;
    unsigned t=get(b,b->tasks,task),g=get(b,t,"grid"),o=get(b,g,"origin");
    FiveCityDesc *d=&city.desc;
    if(memcmp(ptr(b,get(b,t,"sha256"))+1,city.file.name+3,64)||!g||!unique(b,g)||
       !o||*ptr(b,o)!='['||b->tokens[o].next!=o+4||
       !real(b,o+1,&d->origin.x)||!real(b,o+2,&d->origin.y)||!real(b,o+3,&d->origin.z)||
       !real(b,get(b,g,"size"),&d->size)||d->size<=0||
       !number(b,get(b,g,"columns"),&d->columns)||!d->columns||d->columns>4096||
       !number(b,get(b,g,"rows"),&d->rows)||!d->rows||d->rows>4096||
       !number(b,get(b,g,"upload"),&d->upload_bytes)||!d->upload_bytes||
       city.file.bytes<d->columns*d->rows*sizeof(FiveCityRecord))return 0;
    *out=city;out->desc.file=out->file.name;return 1;
}

int five_bundle_pcm(const FiveBundleFile *f,const void *data,size_t bytes,
                    const int16_t **pcm,unsigned *frames,unsigned *channels){
    uint32_t h[4];
    if(!pcm||!frames||!channels||bytes<16||((uintptr_t)data&1)||!five_bundle_verify(f,data,bytes)||
       (strcmp(f->kind,"wav")&&strcmp(f->kind,"sound"))||strcmp(f->name+68,"f5a"))return 0;
    memcpy(h,data,16);
    if(memcmp(h,"F5A1",4)||h[1]!=1||!h[2]||h[2]>48000*120||(h[3]!=1&&h[3]!=2)||bytes!=16+h[2]*h[3]*2)return 0;
    *pcm=(const int16_t *)data+8;*frames=h[2];*channels=h[3];return 1;
}
int five_bundle_water(const FiveBundleFile *f,const void *data,size_t bytes,FiveWaterConfig *out){
    _Static_assert(sizeof(FiveWaterConfig)==128,"water ABI");
    FiveWaterConfig c;
    if(!out||bytes!=sizeof c||!five_bundle_verify(f,data,bytes)||strcmp(f->kind,"water")||strcmp(f->name+68,"bin"))return 0;
    memcpy(&c,data,bytes);
    if(!five_water_valid(&c))return 0;
    *out=c;return 1;
}
int five_bundle_lights(const FiveBundleFile *f,const void *data,size_t bytes,FiveLocalLight out[4],unsigned *count){
    _Static_assert(sizeof(FiveLocalLight)==48,"light ABI");
    if(!out||!count||bytes%48||bytes>192||!five_bundle_verify(f,data,bytes)||
       strcmp(f->kind,"lights")||strcmp(f->name+68,"bin"))return 0;
    for(unsigned i=0;i<bytes;i+=48){
        float v[12];memcpy(v,(const char *)data+i,48);
        for(unsigned j=0;j<12;j++)if(!isfinite(v[j]))return 0;
        for(unsigned j=6;j<9;j++)if(v[j]<0||!isfinite(v[j]*v[10]))return 0;
        if(v[9]<=0||v[10]<0||v[11]<-1||v[11]>=1||!isfinite(v[3]*v[3]+v[4]*v[4]+v[5]*v[5]))return 0;
    }
    memcpy(out,data,bytes);*count=bytes/48;return 1;
}

static int parse_component(const FiveBundleFile *f,const unsigned char *raw,const char *json,
                           unsigned footer,Token *scratch,unsigned capacity,FiveBundleComponent *out){
    unsigned limit=f->bytes-12-footer,pos=0,offset=0,count=0;
    Doc doc={.json=json,.tokens=scratch,.capacity=capacity};
    Doc *b=&doc;
    if(!parse(b,&pos,footer,0)||pos!=footer||*ptr(b,0)!='['||b->count<3||!unique(b,1))return 0;
    unsigned root=scratch[1].next;
    if(root>=b->count||scratch[root].next!=b->count||*ptr(b,root)!='['||root+1>=b->count)return 0;
    if(!strcmp(f->kind,"scene")){
        if(!eq(b,root+1,"record")||root+2>=b->count||!eq(b,root+2,"Prepared"))return 0;
    }else if((strcmp(f->kind,"actor")&&strcmp(f->kind,"clip")&&strcmp(f->kind,"collision"))||
             !eq(b,root+1,"map"))return 0;
    EACH_KEY(b,1,k){
        unsigned start,n;
        if(!hash(b,k)||*ptr(b,k+1)!='['||scratch[k+1].next!=k+4||
           !number(b,k+2,&start)||!number(b,k+3,&n)||!n||start!=offset||n>limit-offset||
           (raw&&!digest_matches(raw+start,n,0,ptr(b,k)+1)))return 0;
        offset+=n;count++;
    }
    if(offset!=limit)return 0;
    *out=(FiveBundleComponent){ptr(b,root),len(b,root),count,doc,raw,root,raw?NULL:f,NULL};return 1;
}

int five_bundle_component(const FiveBundleFile *f,const void *data,size_t bytes,
                          Token *scratch,unsigned capacity,FiveBundleComponent *out){
    const unsigned char *raw=data;
    if(!out||!scratch||bytes<12||!five_bundle_verify(f,data,bytes)||strcmp(f->name+68,"f5x")||
       memcmp(raw+bytes-4,"F5X1",4))return 0;
    uint64_t footer;
    memcpy(&footer,raw+bytes-12,8);
    if(!footer||footer>bytes-12)return 0;
    return parse_component(f,raw,(const char *)raw+bytes-12-footer,footer,scratch,capacity,out);
}
int five_bundle_index(const FiveBundleFile *f,FiveBundleReadAt read_at,void *source,
                      void *footer,unsigned cap,Token *tokens,unsigned count,FiveBundleComponent *out){
    unsigned char end[12];
    if(!out||!read_at||!f||!footer||!tokens||!filename(f->name)||strcmp(f->name+68,"f5x")||
       !memchr(f->kind,0,sizeof f->kind)||f->bytes<12||f->bytes>0x7fffffff||
       !read_at(source,f->bytes-12,end,12)||memcmp(end+8,"F5X1",4))return 0;
    uint64_t n;
    memcpy(&n,end,8);
    if(!n||n>cap||n>f->bytes-12||!read_at(source,f->bytes-12-n,footer,n))return 0;
    return parse_component(f,NULL,footer,n,tokens,count,out);
}
#include "bundle_ranges.inc"
#include "bundle_pages.inc"
#include "bundle_stream.inc"
