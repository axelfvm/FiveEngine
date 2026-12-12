# Render migration validation - 2026-12-12

The independent ARM library and temporary sandbox package compiled successfully
with VitaSDK. Thirteen shader sources and cached GXP programs passed their hash
checks. ARM/Unicorn tests passed for existing core systems and the added
orthographic projection, weighted surface/normal reference, analytic water
derivatives, invalid inputs, cyclic climate keys and interrupted transitions.

The native-bridge Vita3K smoke passed with an isolated profile and a small
procedural scene. It exercised a 64-bone palette using bone 63, a 256-square
shadow map at 15 Hz, point/spot lights, two water waves, day/night climate,
HDR disable/recreation and streamed cell unload/reload. Feature disable stopped
water draws and shadow updates, freed the shadow target and removed local
lights. Re-enabling restored the systems. Error counters remained zero for
resources, stream reads, audio output, HDR and rendering features.

Frozen LDR framebuffer comparisons (mean absolute RGB channel difference on
the 0..255 scale):

| Comparison | Result |
| --- | ---: |
| Shadow enabled/disabled | 0.076889 |
| GPU skinning versus CPU surface reference | 0.000000 |
| Day/night climate | 85.840370 |
| Local lights enabled/disabled | 1.297458 |
| Only water phase advanced | 0.863172 |

These are visual integration checks, not image-quality scores. The generated
report retains full snapshots and cumulative counters. GPU mesh storage was
90112 bytes in the sample and fell by 4096 bytes when its streamed floor
unloaded, then returned to the original amount. Shadow color storage was
262144 bytes while enabled, zero while disabled; depth/driver storage is
additional. The sample is deliberately small and does not establish a real
world content budget.

The latest machine-readable evidence is kept locally in `build/smoke-report.json`,
with `build/validation-*.png`, the process log and build report. Discardable VPKs,
objects, shader caches and emulator profile are removed after validation;
the ARM library and evidence are retained. No canonical content, final VPK,
original engine or external firmware is modified by this validation.

Physical Vita performance, large scenes, long sessions and audio quality have
not been tested. No claim of physical 60 FPS or universal performance parity
is made from this emulator run.
