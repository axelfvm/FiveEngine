#ifndef FIVE_H
#define FIVE_H
#include <stddef.h>
#include <stdint.h>
#ifdef __cplusplus
extern "C" {
#endif
typedef struct { float x,y,z; } FiveVec3;
typedef struct { float m[16]; } FiveMat4;
typedef struct { FiveVec3 min,max; } FiveBounds;
typedef struct { float x,y,z; uint32_t color; } FiveVertex;
typedef uint32_t FiveMesh;
typedef uint32_t FiveTexture;
/* Touch. Positions are screen pixels (0..960, 0..544) for both panels; the
 * back panel maps its active area to the same range. force is 0..1. id stays
 * the same while a finger remains down. A lifted finger is reported once more
 * with FIVE_TOUCH_ENDED at its last position. available is 0 when the panel
 * does not exist (PS TV) or could not be started. */
enum {FIVE_TOUCH_FRONT=0,FIVE_TOUCH_BACK=1,FIVE_TOUCH_POINTS=8};
enum {FIVE_TOUCH_BEGAN=1,FIVE_TOUCH_HELD=2,FIVE_TOUCH_ENDED=3};
typedef struct {float x,y,force;unsigned id,phase;} FiveTouch;
typedef struct {unsigned count,available;FiveTouch points[FIVE_TOUCH_POINTS];} FiveTouchPanel;
typedef struct {
    uint32_t held,pressed,released;
    float move_x,move_y,look_x,look_y;
    FiveTouchPanel touch[2]; /* FIVE_TOUCH_FRONT, FIVE_TOUCH_BACK */
} FiveInput;
enum { FIVE_UP=1u, FIVE_DOWN=2u, FIVE_LEFT=4u, FIVE_RIGHT=8u,
       FIVE_CROSS=16u, FIVE_CIRCLE=32u, FIVE_SQUARE=64u, FIVE_TRIANGLE=128u,
       FIVE_L=256u, FIVE_R=512u, FIVE_START=1024u, FIVE_SELECT=2048u };
typedef struct {
    const char *data_root;
    unsigned fps; /* 30 or 60; 0 disables pacing for benchmarks. Does not change CPU/GPU clocks. */
    float deadzone;
    uint32_t clear_color;
} FiveConfig;
typedef struct {
    unsigned frames,draw_calls,triangles,mesh_bytes,resource_errors;
    float fps,update_ms,render_ms;
    float fence_ms,submit_ms,swap_ms,worst_ms;
    unsigned material_hits,matrix_hits;
} FiveStats;
typedef struct {
    int (*load)(void *user);
    void (*update)(void *user,const FiveInput *input,float dt);
    void (*draw)(void *user);
    void (*unload)(void *user);
    void *user;
} FiveApplication;
/* RGBA packed little endian, independent of any platform header. */
#define FIVE_RGBA(r,g,b,a) ((uint32_t)(r)|((uint32_t)(g)<<8)|((uint32_t)(b)<<16)|((uint32_t)(a)<<24))
int five_run(const FiveConfig *config,const FiveApplication *app);
void five_quit(void);
const FiveStats *five_stats(void);
/* Components may use these portable math/query functions without a GPU. */
FiveMat4 five_identity(void);
FiveMat4 five_multiply(FiveMat4 a,FiveMat4 b);
FiveMat4 five_translation(FiveVec3 position);
FiveMat4 five_rotation_y(float radians);
FiveMat4 five_perspective(float fov_y,float aspect,float near_z,float far_z);
FiveMat4 five_orthographic(float left,float right,float bottom,float top,float near_z,float far_z);
FiveMat4 five_look_at(FiveVec3 eye,FiveVec3 target,FiveVec3 up);
int five_ray_bounds(FiveVec3 origin,FiveVec3 direction,FiveBounds bounds,float max_distance,float *distance);
float five_axis(unsigned char value,float deadzone);
/* Row-major affine 3x4 bone matrices. Output storage belongs to the caller. */
typedef struct {float m[12];} FiveBone;
typedef struct {FiveVec3 position;uint16_t joint[4];float weight[4];} FiveSkinVertex;
int five_skin(const FiveSkinVertex *vertices,unsigned count,const FiveBone *bones,unsigned bone_count,FiveVec3 *out);
int five_pose_blend(const FiveBone *a,const FiveBone *b,unsigned count,float weight,FiveBone *out);
/* Local names only; rejects absolute paths and parent traversal. */
int five_data_path(char *out,size_t capacity,const char *root,const char *name);
/* Resource creation/destruction belong to load/update, never worker threads. */
FiveMesh five_mesh_create(const FiveVertex *vertices,unsigned count,const uint16_t *indices,unsigned index_count);
void five_mesh_destroy(FiveMesh mesh);
void five_mesh_draw(FiveMesh mesh,const FiveMat4 *model_view_projection);
FiveTexture five_texture_load(const char *name);
void five_texture_destroy(FiveTexture texture);
void five_sprite_draw(FiveTexture texture,float x,float y,float scale_x,float scale_y);
void five_rectangle(float x,float y,float width,float height,uint32_t color);
#ifdef __cplusplus
}
#endif
#endif
