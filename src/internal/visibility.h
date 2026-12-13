#pragma once
#include "five_systems.h"
void five_draw_partition(FiveDrawList *list,unsigned first,unsigned step);
void five_draw_merge(FiveDrawList *list,const FiveDrawList *other);
/* Renderer hooks used by five_draw_submit: prepare once per list, then ask
 * per list position. Both return 0 when the renderer did not prepare it. */
int five_render_prepare_list(const FiveDrawList *list);
int five_render_draw_prepared(const FiveDrawList *list,unsigned position);
/* Ends the list: restores GXM defaults kept across its draws. */
void five_render_list_end(void);
