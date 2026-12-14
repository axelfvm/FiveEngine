# Optional render systems

All APIs below belong to the presenting thread. Applications supply their own
assets and authored values; there are no fixed world names, characters, data
banks or mission assumptions. The library does not change Vita clocks. Tests
use a disposable sandbox package, preserving the final package and canonical
content outside this repository.

## Optional FXAA and unfiltered overlay

The default `FIVE_POST_DIRECT` adds no offscreen target to an LDR application.
Call `five_post_mode(FIVE_POST_FXAA)` from load or update to opt in. A failed
configuration leaves the previous mode unchanged. `FIVE_POST_COPY` is an
unfiltered control that uses the same offscreen LDR scene path. Applications
may switch back to DIRECT without restarting. The scene stays RGBA8 in LDR;
HDR reuses its existing display-encoded tone mapping output. The app is never
asked to draw its scene twice.

Register HUD/UI drawing with `five_post_overlay(callback, user)` and remove
those draws from the scene callback. The overlay runs after composition, with
the 960 × 544 viewport in all three modes. It is not filtered. A NULL callback
clears the overlay. Enabling FXAA for an application that still draws a HUD
inside the scene will filter that HUD too.

FXAA only samples the composed color. It early-outs on low contrast, uses the
source dimensions for texel offsets and clamps edges. It does not supply
temporal anti-aliasing, replace mipmaps, or enable MSAA. Without HDR the extra
native-size color/depth target costs about 4 MiB before driver allocations.
The renderer waits before sampling the finished offscreen image and fences its
lifetime when switching modes.

`five_post_stats()` reports the selected mode (not an assertion that every
frame used it), actual filtered and copy frame counts, errors/fallbacks, and
the last scene wait and composition submission in microseconds. These are
host-side timings, not GPU timestamps.

Build a procedural comparison with `python -B tools/build.py --benchmark fxaa`.
The sample controls are Left (direct), Right (copy), Up (FXAA) and Down
(toggle HDR). The isolated image test is
`python -B tools/test_fxaa_vita3k.py --emulator <native-bridge-exe> --firmware <profile>`.
It checks unchanged direct/copy output, changed edge pixels, untouched flat
areas and overlay, and mode round-trips including HDR. Reports are written in
`build/fxaa-validation`. Neither the sample nor the image checks establish
performance on a physical Vita.

## Fast opaque surfaces

`five_opaque_prepare` registers two cheaper fragment programs; call it during
load, outside draw (idempotent, released at renderer shutdown).
`five_opaque_draw` then draws a rigid opaque LDR surface with `FIVE_FAST`
(texture color only) or `FIVE_LAMBERT` (fixed sun/ambient in the shader,
independent of `five_lighting_set`). Tint, emission, local lights, shadows and
fog are ignored; culling and depth writes follow the material. Skinned or water
meshes, transparent or alpha-tested materials, an active HDR scene, an invalid
style or a missing prepare draw nothing and increment the feature error count.

## Local lights and climate

`five_local_lights_set(lights, count)` accepts at most four lights. A zero
direction selects a point light. A nonzero direction selects a spotlight, with
cone_cos in [-1,1). Directions are normalized on submission. Radius must be
positive; intensity and RGB nonnegative. Falloff is `(1-distance/radius)^2`
inside the sphere and zero outside. Spots also have a smooth cone attenuation.
No extra geometry pass is used. The application selects nearby lights; there
is no hidden scan of every light in a scene. Passing NULL,0 disables them.

`five_climate_sample` evaluates sorted, strictly increasing hour keys on a
24-hour cycle. Midnight wraps to the last/first keys, including negative hours.
`five_climate_transition` starts from the state's current sample, so interrupting
a transition does not jump back to an old endpoint. Initialize current before
the first transition, and call `five_climate_step` with nonnegative elapsed dt.
Directions are normalized after blending; opposing directions use the nearest
endpoint if their interpolation degenerates.

`five_climate_apply` updates sunlight, ambient, distance fog, background color,
camera eye and the additional HDR exposure bias, without reallocating targets.
The caller supplies the game clock; there is no hardcoded time progression.
Wind, rain and temperature are interpolated metadata for application simulation.
This layer does not draw rain, snow or volumetric clouds. Call apply whenever
the sample or eye changes. Fog RGB is authored in [0,1]; shading/tonemapping
uses linear RGB internally. Existing colored debug primitives are not lit by
the material shader; static, skinned and water surfaces share that shader.

## Directional shadows

```c
FiveShadowConfig shadows = {256, 15, 32, 1, .002f, .8f};
five_shadow_configure(&shadows);
FiveMat4 light_vp = five_multiply(
    five_orthographic(-20,20,-20,20,.1f,100),
    five_look_at(light_position,focus,up));
five_shadow_scene(&world,&light_vp);
```

The world and borrowed bone poses must remain alive until detached with
`five_shadow_scene(NULL,NULL)`. The matrix is copied. Shadow rendering runs
after frame-arena acquisition, before the main scene, at the requested rate.
Static and GPU-skinned material meshes use the same vertex transformation in
both passes. Transparent/no_shadow objects, water and colored debug geometry
do not cast. Alpha-tested casters sample their material texture and tint alpha.
Supply conservative local bounds for animated poses to avoid incorrect culling.

The map stores encoded depth in RG of an RGBA8 texture. It uses one comparison
or four comparisons for PCF. Outside the map, directional light is unshadowed.
Ambient/local lights are unaffected. The bias is in normalized shadow depth.
The application supplies the light matrix, focus region and texel snapping if
required. This is one map, without cascades or point/spot shadow maps.

Resolution is restricted to 128,256,512; update rate to 1..60 Hz; caster count
to 1..256. The example uses 256,15 Hz,32 casters. `shadow_bytes` reports color
storage only (256 KiB at 256); the render target's depth/driver allocations are
additional. Updating waits for previous readers before overwriting the map,
and waits for the pass before sampling it. Disabling drains pending GPU work
and frees the target. Reconfiguration temporarily holds old/new allocations
so allocation failure can preserve the old configuration.

## Mipmaps

Power-of-two RGBA and PNG textures with sides of at least 8 pixels get a full
mip chain (down to 4 pixels), built at creation with rounded 2x2 averages, and
trilinear filtering. The chain costs about a third more memory;
`five_texture_memory(w, h)` returns the allocated size for budgets, and the
city, terrain and bundle streamers use it. `five_texture_mipmaps(0)` disables
chains for textures created afterwards. BC (DDS) bundle textures upload the chain from the level chosen by page
distance while levels keep at least 16 pixels (`five_texture_bc_levels`).

## Precomputed draws

For lists of at least 16 objects, `five_draw_submit` precomputes the vertex
work of rigid surfaces (regular and compact meshes without pose): MVP, normal
and shadow matrices, uniform buffer, and GXM precomputed vertex state and
draw. The drawing thread and the core 1 and 2 jobs share that work; the
drawing thread then sets fragment state in list order and issues
`sceGxmDrawPrecomputed`. Skinning, instances, water and objects beyond the
half of the per-frame uniform arena use the regular path. `prepared_draws`
counts these draws. Within one list, GXM state that did not change since the
previous draw (programs, textures, fragment uniforms, cull and depth) is not
sent again; defaults are restored once when the list ends.

## Basic surface program

Opaque, non-alpha-tested, non-water draws in frames without a valid shadow map
or local lights use `surface_basic_f`: texture, directional and ambient light,
emission, fog, gamma and HDR output, without the shadow, local-light and water
code. Output matches the full program in that case (pixel-identical frozen
frames in Vita3K); the compiled program is about 3.4 times smaller. It has its
own uniform layout and per-material cache. `basic_draws` counts these draws.

## Alpha test and hidden-surface removal

Opaque materials with `alpha_cutoff == 0` automatically use `surface_solid_f`,
the surface program without `discard`, so PowerVR hidden-surface removal stays
active. Alpha-tested and transparent materials keep the original program.
`solid_draws` in `five_render_features_stats` and telemetry counts these draws.
The uniform layout of both programs is checked at load; on mismatch the
alpha-tested program is used. The district `--effects` build does not use it.

## Rigid instancing

`five_instanced_create` builds a mesh with up to `FIVE_INSTANCE_MAX` (64)
replicas of a rigid surface; `five_instanced_draw` renders up to that many
instances in one draw, each placed by an affine `FiveBone`. It reuses the GPU
skinning program. `five_draw_submit` batches visible opaque objects sharing an
instanced mesh and material across the list; transparent ones only merge with
consecutive neighbours. The skinning palette uses its own uniform buffer sized
to the bones in the draw (48 bytes each) plus about 300 bytes of matrices, from
the shared 512 KiB per-frame arena. Shadows draw instances one by
one. Normals are exact for rotations and uniform scale.

## GPU skinning

`FiveGpuSkinVertex` stores a surface vertex, four float weights and four byte
joint indices (52 bytes). Weights must be finite, nonnegative and sum to one
within 0.0001. All four indices must be below the declared palette size, even
when their weight is zero. Palettes support 1..64 row-major affine 3x4 bones.

`five_skin_mesh_create` copies indexed immutable bind vertices at load time.
`five_skin_mesh_draw` uploads only transforms and palette to the current fenced
uniform arena. It never CPU-deforms or reallocates the vertex buffer per frame.
Position and normal are deformed by four influences. Bone normals assume rigid
bone transforms; nonuniform scale/shear within bones requires a separate normal
palette. The model matrix still uses inverse-transpose normal transformation.

A world object with pose != NULL uses GPU skinning; bone_count must match the
mesh's declared palette size. The world borrows poses. `five_skin_surface` is a
portable CPU reference/explicit fallback that produces static surface vertices
and normals into caller storage. It does not silently switch paths on a shader
failure. Mesh creation reports failure so the application can choose a fallback.

Each maximum-size palette occupies about 3 KiB of uniform data per submission,
plus transforms. Many skinned shadow casters and visible instances share the
512 KiB per-frame uniform arena; exceeding it reports an error. Choose shadow
caster/upload budgets for the scene instead of assuming unlimited instances.

## Water

`five_water_create` builds an immutable regular grid once. Choose 1..64 rows
and columns. `five_water_draw` performs displacement and analytic normals in
the vertex shader, with up to four sine waves. Material tint/alpha, directional
and local lights, distance fog, approximate sky Fresnel and sun highlight are
combined in one forward pass. Water is normally transparent and double-sided;
draw it after opaque geometry, ordering multiple water patches as needed.

Wave directions are normalized. Wavelength is in world units; speed is phase
radians per second. Positions are relative to the patch center. CPU
`five_water_sample(config,seconds,x,z,...)` evaluates the same height and normal
formula, for application buoyancy/queries; x/z are world coordinates. Time is
caller-supplied, finite and limited to +/-100000 seconds. Applications with
longer sessions should manage wave phases/rebasing rather than lose float
precision. Queries evaluate the mathematical surface beyond patch bounds;
the application tests whether a point belongs to its patch.

This is an analytic surface, without a fluid solver, shoreline/foam banks,
underwater volumes, refraction or screen-space reflection. Wind/rain metadata
can drive authored wave selection; changing climate does not secretly change
the wave parameters and invalidate CPU height queries.

## Verification and controls

The sandbox enables the features explicitly and uses only a small procedural
scene. SQUARE toggles shadows/local lights/water; R toggles shadows alone; UP
toggles local lights. L toggles authored day/night samples. SELECT freezes
procedural time, DOWN switches to a frozen CPU skin reference, and RIGHT
advances only wave phase. These are sandbox diagnostics, not application input
rules. CPU reference is a snapshot: freeze first to compare identical poses.

The smoke test uses native framebuffer captures, frozen LDR comparisons and
HTTP metrics. It checks shadow/light/wave/climate differences, GPU/CPU image
agreement with the highest palette index, HDR reinitialization, feature
enable/disable and streaming eviction/reload. Source/ARM tests cover projection,
weighted position/normal deformation, wave derivatives and climate validation,
midnight wrapping and interrupted transitions. Captures/reports are retained
as evidence; disposable packages, emulator profiles and caches are cleaned.

These tests establish functional integration in Vita3K. They do not establish
physical Vita frame times, large-scene budgets, thermal behavior or long-session
stability. Those require measurements on the device with representative content.
