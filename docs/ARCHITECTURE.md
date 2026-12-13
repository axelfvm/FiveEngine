# Architecture

`include/five.h` and `include/five_systems.h` expose a C API without SDK types.
Applications supply their resource root, state, content and rules. The build
has an explicit source list and needs no content installation from another
project. All changes belong to this repository.

## Integrated systems

| System | Current implementation | Bounds and ownership |
| --- | --- | --- |
| Lifecycle/input | load/update/draw/unload, normalized sticks, deadzone, buttons, inactivity refresh | One presenting thread; application state via user pointer |
| Rendering | Colored meshes, PNG sprites, procedural RGBA textures, lit textured surfaces | 255 mesh, 255 texture, 255 material slots with generation handles |
| Materials | Tint, directional/ambient lighting, emissive factor, alpha test/blend, two-sided surfaces, inverse-transpose normals | Material retains its texture; release material before texture |
| Local lighting | Point/spot forward illumination with finite-radius falloff | Up to four caller-selected world-space lights |
| Shadows | Cached directional map, alpha-tested static/skinned casters, optional 2x2 PCF | 128/256/512 resolution, 1..60 Hz, explicit caster budget |
| Scene | Instances, local bounds, sphere-then-box frustum culling, distance cutoff, resident-mask LOD selection, heapsort ordering, linear partition merge | Caller-owned world of `FIVE_WORLD_CAPACITY` objects (default 1024, up to 2047); opaque near-first or grouped by material/mesh, transparent far-first |
| Floating origin | Double-precision accumulated origin, snapped shifts, world and streamer rebase | Caller applies the shift to its own positions; outside draw and draw-worker jobs |
| Streaming | Asynchronous offset/length reads, deduplication, pinning, LRU cache, distance-driven scene cells with hysteresis | 32 blobs and 32 cells; caller selects CPU/GPU budgets |
| Audio | PCM16 mono/stereo 48 kHz, WAV loading, pan/gain, loops, saturated stereo mix | 32 clips, 16 voices, 64-command queue, 8 MiB total clip budget |
| HDR | RGBA16F scene, GPU luminance reduction, exposure adaptation/history, filmic tonemap, camera cut | Explicit opt-in; default 480x272, 15 Hz metering; configurable up to 960x544 |
| Animation | Four-weight CPU/GPU skinning, sampled affine pose blending, clamped/looped clips | GPU palette up to 64 affine bones, immutable bind mesh, fenced uniforms |
| Water | Resident grid, four analytic GPU waves, derived normals, approximate sky reflection/highlight | Grid up to 64x64 cells; CPU height/normal query uses the same waves |
| Climate | Authored cyclic day keys, continuous weather transitions, sunlight/ambient/fog/background/exposure | Up to 64 keys; caller owns clock, curves, wind/rain metadata |
| Collision | Ray/AABB and substepped sliding character with gravity/ground state | Authored obstacle boxes; maximum 256 movement substeps |
| Particles | Lifetime, acceleration, movement, stable compaction | Caller-owned particle buffer; simulation only |
| Navigation | Directed graph shortest path, nonnegative costs, unreachable-path handling | 256 nodes, caller-owned scratch; no heap allocation |
| Assets | OBJ to little-endian F5M1 importer and validated runtime surface loader | Convex polygon fan triangulation; split meshes above 65535 vertices/indices |
| Debug | Optional read-only HTTP `/status`, JSONL output, frame/resource/stream/audio/HDR counters | Network and file work on a separate worker; snapshot once per second |

`FiveObject.transparent` must match the material's transparent flag. Bounds are
in object-local coordinates; transforms and camera matrices are column-major.
Cell centers and eye coordinates must use the same world coordinate system.

## Streaming contract

Start the blob service with `five_stream_start(budget)` during load. All public
requests, releases, queries and cell updates belong to the presenting thread.
The worker only fills reserved CPU buffers and publishes READY after the full
read. It never calls GXM or creates render resources.

A blob stays valid while pinned. Releasing it relinquishes the pointer; it can
then be evicted. Queued/reading and pinned blobs cannot be evicted. Oversized
or exhausted requests return zero without exceeding the CPU budget. FAILED
reads stay cached until eviction or shutdown. Names are relative to data_root;
parent traversal and absolute names are rejected. File ranges are below 2 GiB.

World streaming borrows a world and an immutable array of cell descriptions.
Descriptions and their filename strings must outlive the streamer. Each cell
contains one F5M1 surface and references a caller-owned material. Update first
unloads distant cells, then requests near cells. An upload allowance of 0..4
limits promotions per update; sample uses one. GPU mesh memory is budgeted
separately from CPU blobs, including page rounding. Failed cells stop retrying
until the observer leaves their unload distance. Shutdown the cell streamer
before destroying its world/materials or stopping the blob service. Initialize
only a new or previously shut down streamer.

## GPU lifetime and performance

GXM submission runs on the presenting thread. GPU resource creation and
destruction are rejected during draw. Immutable vertex buffers are mapped once
with their original U16 indices. Meshes accept up to 65535 submitted indices.
Mesh and texture handles expire immediately on destroy. Allocations retire on
the last submitted slot (128 entries per slot). Saturation, serial fallback
and HDR shutdown drain GPU readers before freeing memory. Texture destruction fails while retained by a material.

Transient storage uses two 2 MiB arenas with per-slot fragment notifications
and two lazy 512 KiB uniform arenas (`FIVE_UNIFORM_BYTES`). Reuse waits for that slot's completion.
The serial fallback drains outstanding work. Overflow reports failure rather
than overwriting submitted memory. No automatic CPU/GPU clock change is made.

HDR allocates persistent targets when enabled, not every frame. Its reduction
chain is 256/64/16/4 square, followed by ping-pong exposure and a tonemap pass.
Metering is throttled; exposure is retained between meter updates. Inter-pass
GPU waits are retained for resource safety; removing those waits requires a
separate dependency/fence validation. HDR costs GPU time and memory and is
disabled by default in the library. The sample explicitly enables it. The
HDR clear follows the configured background and applied climate color.

Audio mixes blocks of 512 stereo frames on its worker. Play/stop enqueue bounded
commands without blocking. Creating/copying clips and WAV decoding happen
outside draw. Destruction sends a stop/fence command and waits before freeing
the source. Shutdown joins the worker first. WAV loading temporarily needs an
additional buffer up to the available 8 MiB clip budget. This is clip playback,
not compressed music streaming. A voice overflow drops playback and increments
the dropped counter. Hardware output failures increment the output-error
counter exposed as audio_underruns; this is not a hardware underrun detector.

Debug is optional and starts the network module/pool only when requested. It
currently owns its network initialization; sharing an already initialized
network stack requires application integration. Main-thread snapshots never
wait for the debug lock. Requests have bounded receive/send waits; there are
no mutation or command-execution routes. JSONL is opt-in, appended, and should
be collected/rotated by the application. No CPU-core utilization or free VRAM
percentage is fabricated from frame timings.

## Assets and shader builds

F5M1 is a 16-byte header (`F5M1`, version 1, vertex count, index count), then
vertices (position xyz, normal xyz, UV; eight f32 values), then u16 indices.
All fields are little endian. Buffer input must be 4-byte aligned. The loader
checks the exact size, finite vertices, triangle counts and index bounds.
The OBJ importer supports explicit normals/UVs and negative indices; it can
generate flat normals. It does not import MTL, rigs or concave polygons.

```powershell
python -B tools/import_obj.py mesh.obj data/models/mesh.f5m
```

Normal builds verify every cached GXP against shader-source and program hashes.
They do not require a shader compiler. Regeneration is explicit and uses
`tools/cg/psp2cgc.exe` by default; `FIVE_CG_COMPILER` overrides the path:

```powershell
python -B tools/build_shaders.py
python -B tools/build_shaders.py --check
```

The repository keeps the proprietary compiler binary at the owner's request.
It is not covered by the MIT license; review its terms before any public push
(see THIRD_PARTY.md). The available open-shacccg build
does not yet compile the full HDR shader set; selecting it does not guarantee
successful regeneration. Cached programs allow ordinary builds without it.

## Verification and remaining migration

ARM tests execute production CPU code in Unicorn, including delayed GPU arena
fences, stale handles, culling/order, LOD, character movement, particles, clip
loops, navigation, saturated audio mixing and cell lifecycle/budgets. The
independent Vita3K smoke test renders the streamed material, exercises audio
commands, toggles HDR, unloads/reloads a cell, and checks actual HTTP counters.
It also compares frozen frames for shadows, local lighting, water waves,
day/night climate and GPU skinning against a CPU reference using bone 63.
It uses an isolated emulator profile with user-supplied firmware. Its audio
output is muted: audible quality is not validated by the smoke test.

These systems are integrated, but full subsystem parity is still pending:
normal/specular texture maps, skeletal animation graphs, particle drawing,
precipitation rendering, cascaded/local-light shadows, water refraction,
general rigid-body/vehicle physics, cooked skeletal assets, script
bindings and remote deployment/control. Private migration material remains
ignored and excluded from compilation. Existing format-specific or gameplay
adapters are not public engine functionality simply because a private copy
exists. A visual editor and additional platforms are separate extensions.

Physical Vita performance, audio quality and long-session memory behavior
remain unverified. Emulator FPS is not a physical Vita benchmark.

Contracts and examples for the migrated render features: [RENDERING.md](RENDERING.md).
File-driven projects, static multi-material scenes, prefabs and the asset
pipeline are implemented; see [PROJETOS-CENAS.md](PROJETOS-CENAS.md).

Logical entities, C behavior components, deferred events and timers are
implemented independently of rendering. Scene files bind registered behavior
types; fixed pools and bounded dispatch avoid internal per-frame allocation.
This does not implement a scripting VM. See [ENTIDADES-COMPORTAMENTOS.md](ENTIDADES-COMPORTAMENTOS.md).
