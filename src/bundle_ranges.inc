/* Pin active ranges across updates. The platform worker owns the actual
 * memory and can evict it after all references have been released. */
static void release_ranges(FiveBundleStream *s){
    while(s->read_count){
        FiveBlob h=s->reads[--s->read_count].blob;
        if(s->io_error||s->pending)five_stream_discard(h);
        else five_stream_release(h);
    }
    s->pending=s->io_error=0;
}
static const unsigned char *range_bytes(const FiveBundleComponent *c,unsigned start,unsigned n,
                                        unsigned chunks,unsigned single){
    if(c->payload)return c->payload+start;
    FiveBundleStream *s=c->owner;
    if(!s||!c->external)return NULL;
    if(!n)return (const unsigned char *)"";
    unsigned i=0;
    while(i<s->read_count&&(s->reads[i].offset!=start||s->reads[i].bytes!=n))i++;
    if(i==s->read_count){
        if(i==FIVE_BUNDLE_READS){s->io_error=1;return NULL;}
        FiveBlob blob=five_stream_request(c->external->name,start,n);
        if(!blob){
            FiveStreamStats stats=five_stream_stats();
            if(stats.pending&&n<=stats.budget_bytes)s->pending=1;
            else s->io_error=1;
            return NULL;
        }
        s->reads[i]=(FiveBundleRead){blob,start,n,0};
        s->read_count++;s->requests++;s->requested_bytes+=n;
    }
    FiveBundleRead *r=s->reads+i;
    FiveStreamState state=five_stream_state(r->blob);
    if(state==FIVE_STREAM_QUEUED||state==FIVE_STREAM_READING){s->pending=1;return NULL;}
    unsigned bytes=0;
    const unsigned char *data=five_stream_data(r->blob,&bytes);
    if(state!=FIVE_STREAM_READY||!data||bytes!=n){s->io_error=1;return NULL;}
    if(!r->verified){
        const Doc *b=&c->footer;
        unsigned used=0;
        if(single){
            if(digest_matches(data,n,0,ptr(b,single)+1))used=n;
        }else{
            for(unsigned k=chunks+1;k<b->tokens[chunks].next;k=b->tokens[k].next){
                char key[65];unsigned length;
                if(!string(b,k,key,sizeof key))break;
                unsigned pair=get(b,1,key);
                if(!pair||!number(b,pair+2,&length)||length>n-used||
                   !digest_matches(data+used,length,0,ptr(b,k)+1))break;
                used+=length;
            }
        }
        if(used!=n){s->io_error=1;return NULL;}
        r->verified=1;
    }
    return data;
}
static FiveBundleTexture *texture_slot(FiveBundleStream *s,unsigned bytes){
    if(bytes>s->grid.texture_budget)return NULL;
    for(;;){
        FiveBundleTexture *empty=NULL,*old=NULL;
        for(unsigned i=0;i<FIVE_BUNDLE_TEXTURES;i++){
            FiveBundleTexture *t=s->textures+i;
            if(!t->handle)empty=t;
            else if(!t->refs&&(!old||t->stamp<old->stamp))old=t;
        }
        if(empty&&bytes<=s->grid.texture_budget-s->texture_bytes)return empty;
        if(!old)return NULL;
        five_texture_destroy(old->handle);
        s->texture_bytes-=old->bytes;s->texture_evictions++;*old=(FiveBundleTexture){0};
    }
}
