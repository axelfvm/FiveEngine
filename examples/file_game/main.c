#include "five_project.h"
#include <math.h>
#ifndef FIVE_PROJECT_FPS
#define FIVE_PROJECT_FPS 60
#endif
static FiveProject *project;static FiveScene *active,*pending;static unsigned alternate;static float clock_time;static int last_error;
static int open_project(void){alternate=0;project=five_project_open("project.f5p");if(!project)return 0;pending=five_scene_begin(project,0);return pending!=NULL;}
static int load(void *user){(void)user;five_debug_start(31338,"ux0:data/fiveengine");return open_project();}
static void update(void *user,const FiveInput *input,float dt){
 (void)user;clock_time+=dt;if(input->pressed&FIVE_START)five_quit();
 if(input->pressed&FIVE_SQUARE){
  if(project){if(pending)five_scene_unload(pending);pending=NULL;if(active)five_scene_unload(active);active=NULL;five_project_close(project);project=NULL;}
  else open_project();
 }
 if((input->pressed&FIVE_CROSS)&&project&&!pending){alternate=!alternate;pending=five_scene_begin(project,five_content_id(alternate?"scene:sunset":"scene:gallery"));}
 if((input->pressed&FIVE_R)&&project&&!pending)pending=five_scene_begin(project,five_content_id("scene:unread"));
 if((input->pressed&FIVE_CIRCLE)&&project&&!pending){FiveScene *cancelled=five_scene_begin(project,0);five_scene_unload(cancelled);}
 if(pending){five_scene_update(pending,1,262144);
  if(five_scene_state(pending)==FIVE_SCENE_READY){FiveScene *old=active;if(old)five_scene_deactivate(old);
   if(five_scene_activate(pending)){active=pending;pending=NULL;if(old)five_scene_unload(old);last_error=0;}
   else {five_scene_unload(pending);pending=NULL;if(old)five_scene_activate(old);last_error=FIVE_CONTENT_RESOURCE;}
  }
  else if(five_scene_state(pending)==FIVE_SCENE_FAILED){last_error=five_scene_error(pending);five_scene_unload(pending);pending=NULL;}
 }
 if(active){
  /* The files own layout/assets. This callback supplies only demo behavior. */
  const char *group=alternate?"node:sunset:pair":"node:gallery:pair";FiveMat4 transform=five_rotation_y(.2f*sinf(clock_time));
  five_scene_set_transform(active,five_content_id(group),&transform);five_scene_update(active,1,262144);
 }
}
static void draw(void *user){
 (void)user;if(active)five_scene_draw(active,960.f/544);
 five_rectangle(24,510,pending?160:80,10,last_error?FIVE_RGBA(230,60,40,255):FIVE_RGBA(60,200,130,255));
}
static void unload(void *user){(void)user;if(pending)five_scene_unload(pending);if(active)five_scene_unload(active);if(project)five_project_close(project);}
int main(void){FiveConfig config={"app0:",FIVE_PROJECT_FPS,.15f,FIVE_RGBA(15,20,30,255)};FiveApplication app={load,update,draw,unload,0};return five_run(&config,&app);}
