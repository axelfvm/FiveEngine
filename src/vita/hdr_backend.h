#pragma once
#include "five_systems.h"
#include "internal/platform.h"
#include <vita2d.h>
#include <math.h>
#include <string.h>
#include <stdio.h>
typedef struct {float curve[3],min_step,max_step,step_mult,threshold,history;} FiveHdrVisual;
typedef struct {float minimum,maximum,tweak,push,dark_at,bright_at,dark[7],bright[7];} FiveHdrSettings;
typedef struct {float steps[30];unsigned count,cursor;} FiveHdrAdapt;
vita2d_texture *hdr_begin_target(void);
vita2d_texture *hdr_resolve(vita2d_texture *scene);
void hdr_scene_mode(int enabled);
int hdr_scene_active(void);
void hdr_clear(uint32_t color);
void hdr_environment_bias(float bias);
void hdr_shutdown(void);
void hdr_camera_cut(void);
