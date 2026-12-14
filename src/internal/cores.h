#pragma once
/* Records which CPU cores each engine thread ran on, as bit masks collected
 * between telemetry samples (bit n = user core n). Vita only. */
enum {FIVE_CORE_MAIN,FIVE_CORE_JOBS,FIVE_CORE_STREAM,FIVE_CORE_AUDIO,FIVE_CORE_ROLES};
void five_cores_note(unsigned role);
unsigned five_cores_take(unsigned role);
/* Optional fourth core (CPU3, normally reserved for the system; available
 * with the CapUnlocker kernel plugin). Detected once at startup by running a
 * probe thread there. 1 when active. */
int five_cores_detect3(void);
int five_cores_core3(void);
/* Affinity for support threads (streaming, audio, telemetry): core 3 when
 * active, otherwise user cores 1 and 2. */
int five_cores_support_mask(void);
/* 1 when the presenting thread was pinned to user core 0 at startup. */
int five_runtime_main_pinned(void);
