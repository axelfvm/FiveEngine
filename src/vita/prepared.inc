/* Precomputed vertex work for draw lists. five_draw_submit asks the renderer
 * to prepare a list once; jobs on the worker cores (and the presenting thread)
 * compute each eligible object's matrices into its own uniform buffer and
 * build a GXM precomputed vertex state and draw. The presenting thread then
 * sets fragment state as usual and issues sceGxmDrawPrecomputed in list
 * order. Only memory is written by jobs; GXM context calls stay here.
 * Eligible: rigid surface and compact meshes without pose. Others, and any
 * object beyond the memory cap, take the regular path. */
/* Up to half of the per-slot uniform arena. */
enum {PREPARE_MIN=16,PREPARE_BYTES=FIVE_UNIFORM_BYTES/2};
static Prepared prepared[FIVE_WORLD_CAPACITY];
static unsigned prepared_positions[FIVE_WORLD_CAPACITY];
static struct {const FiveDrawList *list;unsigned char *memory;unsigned block,uniform,vertex,count;} prep;
static unsigned align16(unsigned n){return (n+15u)&~15u;}
static void prepare_range(unsigned first,unsigned end){
 const FiveDrawList *l=prep.list;
 for(unsigned k=first;k<end;k++){
  unsigned p=prepared_positions[k];Prepared *e=prepared+p;
  const FiveObject *o=l->world->objects+l->order[p];Mesh *m=meshes+slot(l->meshes[p]);
  const SceGxmVertexProgram *program=m->kind==4?compact_program:programs[0].vertex;
  unsigned char *base=prep.memory+(size_t)k*prep.block;
  void *uniforms=base,*state=base+prep.uniform,*draw=base+prep.uniform+prep.vertex;
  FiveMat4 normal,mvp=five_multiply(l->vp,o->transform),light=five_multiply(shadow_matrix,o->transform);
  if(!surface_normal(&o->transform,&normal))continue;
  memset(uniforms,0,prep.uniform);
  const FiveMat4 *matrix[]={&mvp,&normal,&o->transform,&light};int rc=0;
  for(unsigned q=0;q<4;q++)rc|=sceGxmSetUniformDataF(uniforms,programs[0].matrices[q],0,16,matrix[q]->m);
  if(rc<0||sceGxmPrecomputedVertexStateInit(&e->state,program,state)<0||sceGxmPrecomputedDrawInit(&e->draw,program,draw)<0)continue;
  sceGxmPrecomputedVertexStateSetDefaultUniformBuffer(&e->state,uniforms);
  if(sceGxmPrecomputedDrawSetVertexStream(&e->draw,0,m->vertices)<0)continue;
  sceGxmPrecomputedDrawSetParams(&e->draw,SCE_GXM_PRIMITIVE_TRIANGLES,SCE_GXM_INDEX_FORMAT_U16,m->indices,m->count);
  e->ready=1;
 }
}
static void prepare_job(void *data,unsigned index){
 (void)data;unsigned n=prep.count;
 prepare_range(n*(index+1)/3,n*(index+2)/3);
}
int five_render_prepare_list(const FiveDrawList *l){
 prepared_list=NULL;
 if(drawing)batch_begin();
 if(!drawing||!l||!l->world||!programs[0].vertex||l->count<PREPARE_MIN)return 0;
 unsigned n=0;
 for(unsigned p=0;p<l->count;p++){
  const FiveObject *o=l->world->objects+l->order[p];FiveMesh mesh=l->meshes[p];unsigned i=slot(mesh),mi=slot(o->material);
  prepared[p].ready=0;
  if(o->pose||i==RESOURCE_CAPACITY||!meshes[i].vertices||meshes[i].generation!=(mesh>>8)||
     (meshes[i].kind!=1&&meshes[i].kind!=4)||(meshes[i].kind==4&&!compact_program)||
     mi==RESOURCE_CAPACITY||!materials[mi].live||materials[mi].generation!=(o->material>>8))continue;
  prepared_positions[n++]=p;
 }
 if(n<PREPARE_MIN)return 0;
 unsigned vertex=sceGxmGetPrecomputedVertexStateSize(programs[0].vertex),draw=sceGxmGetPrecomputedDrawSize(programs[0].vertex);
 if(compact_program){
  unsigned a=sceGxmGetPrecomputedVertexStateSize(compact_program),b=sceGxmGetPrecomputedDrawSize(compact_program);
  if(a>vertex)vertex=a;
  if(b>draw)draw=b;
 }
 prep.uniform=align16(sceGxmProgramGetDefaultUniformBufferSize((const void*)surface_v));
 prep.vertex=align16(vertex);prep.block=prep.uniform+prep.vertex+align16(draw);
 if(n>PREPARE_BYTES/prep.block)n=PREPARE_BYTES/prep.block;
 unsigned char *memory=n?frame_uniforms_allocate(n*prep.block):NULL;
 if(!memory)return 0;
 prep.list=l;prep.memory=memory;prep.count=n;
 if(!prepared_jobs)prepared_jobs=five_jobs_start();
 FiveJobGroup group={0};
 if(five_jobs_submit(&group,prepare_job,NULL,2)){prepare_range(0,n/3);five_jobs_wait(&group);}
 else prepare_range(0,n);
 prepared_list=l;return (int)n;
}
void five_render_list_end(void){if(drawing)batch_end();}
int five_render_draw_prepared(const FiveDrawList *l,unsigned position){
 if(!l||l!=prepared_list||position>=l->count||!prepared[position].ready)return 0;
 const FiveObject *o=l->world->objects+l->order[position];
 active_prepared=prepared+position;
 surface_submit(l->meshes[position],o->material,&o->transform,&l->vp,NULL,0,0,0);
 active_prepared=NULL;return 1;
}
