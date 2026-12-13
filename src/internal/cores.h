#pragma once
/* Records which CPU cores each engine thread ran on, as bit masks collected
 * between telemetry samples (bit n = user core n). Vita only. */
enum {FIVE_CORE_MAIN,FIVE_CORE_JOBS,FIVE_CORE_STREAM,FIVE_CORE_AUDIO,FIVE_CORE_ROLES};
void five_cores_note(unsigned role);
unsigned five_cores_take(unsigned role);
/* 1 when the presenting thread was pinned to user core 0 at startup. */
int five_runtime_main_pinned(void);
