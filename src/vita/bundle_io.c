#include "five_bundle.h"
#include "internal/platform.h"
#include <stdio.h>
#include <string.h>

static int read_bounded(const char *name,void *buffer,size_t capacity,size_t *size){
    char path[512];
    if(!buffer||five_runtime_drawing()||!five_data_path(path,sizeof path,five_runtime_root(),name))return 0;
    FILE *f=fopen(path,"rb");
    if(!f)return 0;
    long n=fseek(f,0,SEEK_END)?-1:ftell(f);
    int ok=n>=0&&(size_t)n<=capacity&&!fseek(f,0,SEEK_SET)&&fread(buffer,1,n,f)==(size_t)n;
    fclose(f);
    if(ok)*size=(size_t)n;
    return ok;
}
int five_bundle_read(const FiveBundleFile *file,void *buffer,size_t capacity){
    size_t n;
    return file&&file->bytes<=capacity&&memchr(file->name,0,sizeof file->name)&&
           !strpbrk(file->name,"/\\:")&&read_bounded(file->name,buffer,file->bytes,&n)&&
           five_bundle_verify(file,buffer,n);
}
int five_bundle_load(FiveBundle *out,char *buffer,size_t bytes,const char *format,
                     FiveBundleMode mode,FiveBundleToken *arena,unsigned capacity){
    size_t n;
    if(!out)return 0;
    *out=(FiveBundle){0};
    return read_bounded("manifest.json",buffer,bytes,&n)&&five_bundle_open(out,buffer,n,format,mode,arena,capacity);
}

static int read_at(void *source,unsigned offset,void *dst,unsigned n){
    FILE *fp=source;
    return !fseek(fp,(long)offset,SEEK_SET)&&fread(dst,1,n,fp)==n;
}
int five_bundle_index_load(const FiveBundleFile *f,void *footer,unsigned cap,
                           FiveBundleToken *tokens,unsigned count,FiveBundleComponent *out){
    char path[512];
    if(!f||five_runtime_drawing()||!memchr(f->name,0,sizeof f->name)||
       strpbrk(f->name,"/\\:")||!five_data_path(path,sizeof path,five_runtime_root(),f->name))return 0;
    FILE *fp=fopen(path,"rb");
    if(!fp)return 0;
    int ok=!fseek(fp,0,SEEK_END)&&ftell(fp)==(long)f->bytes&&
           five_bundle_index(f,read_at,fp,footer,cap,tokens,count,out);
    fclose(fp);return ok;
}
