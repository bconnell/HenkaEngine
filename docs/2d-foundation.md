# 2D implementation foundation

The owner has initiated the 2D development track while the 3D Golden Path feature campaign is paused. Existing 3D and weather candidates remain separate; their validation and reconciliation are not superseded. This is an initial implementation slice, not first-class 2D completion.

## XY plane and sprite geometry

The initial plane is XY, positive Y up and positive Z facing the camera. The value conversion API in `henka/scene2d.h` maps scalar Z rotation, positive planar scale, position and depth to the existing canonical scene transform. It refuses off-plane rotations and non-unit Z scale rather than silently projecting them. Angles are radians in [-pi, pi], positions/depth within one million units, and planar scale in [0.0001, 10000]. Quaternion sign is irrelevant; the two representations of a half turn are equivalent. Applications still use the canonical scene entity transform setter. This API does not yet enforce a scene-wide plane or parent constraints.

Sprite geometry accepts a bounded pixel rectangle within an atlas (up to 16384 pixels per axis), pixels per unit from 0.0625 to 4096, normalized top-left pivot, horizontal/vertical artwork flips, and the actual texture vertical-flip upload convention. It returns four CCW XY vertices and six indices without allocation. UVs address texel edges: use suitable padding and filtering to avoid atlas bleed. No independent scene identity or resource ownership is introduced.

The graphical client exposes `henka_sprite2d_create_mesh` in `henka/sprite2d.h`, using the existing mesh uploader. Callers own the mesh and can assign it with a compatible unlit material and texture to an existing entity. This is a compatibility path, not dedicated 2D rendering, stable sprite asset identity or automatic sprite-component persistence.

## Evidence and next boundary

The standalone CTest target `henka_scene2d_tests` exercises exact transform conversions at every integer degree, quaternion sign, invalid input preservation, region bounds, winding, pivots and UV flips. The client bridge requires native validation. Next: explicit 2D camera and pixel alignment, canonical sprite components and stable asset references, dedicated batched rendering with ordering/culling, then physics, tilemaps, animation, lighting and graphical authoring. No completed 2D product or package claim.

## Camera, timed animation and render preparation

The new public runtime API in `henka/scene2d_runtime.h` operates on the canonical camera, using an unrolled orthographic XY view. It supports resize, world/framebuffer conversions, pixel-delta pan, cursor-anchored zoom with limits, integer zoom/pixel alignment for odd and even framebuffer sizes, bounds that center undersized worlds, exponential follow smoothing, dead zones, velocity look-ahead and independent parallax factors. The caller composes these operations in the desired order; pixel alignment is a mathematical helper, not a claim of a fully pixel-perfect GPU projection or DPI workflow. It requires initialized camera clip and movement fields and framebuffer dimensions rather than logical window coordinates.

Atlas clips use caller-owned stable region keys, variable integer frame durations and explicit absolute ticks, with one-shot completion, looping, ping pong without duplicated endpoints, frame elapsed ticks and direction. There is no hidden clock or allocation and no event dispatcher or persisted playback component yet.

The CPU preparation path validates canonical world transforms, atlas regions, resource keys and tint before emitting output; generates transformed quads, culls rotated bounding boxes, clip depth, hidden and zero-alpha sprites; orders by layer, order, depth, entity ID and submission index; and groups only adjacent matching texture/material keys. This preserves painter order instead of arbitrarily grouping textures. The caller supplies disjoint input and output arrays sized for at most 65,536 items. This is a CPU render preparation interface, not an executed batched GPU renderer. Actual graphics submission, blending, clipping, stable asset resolution, scene-owned components and persistence remain open.

The standalone `henka_scene2d_runtime_tests` suite includes 441 world/screen round trips, odd/even pixel alignment, anchor zoom, bounds and follow partition checks, 1000 loop/ping-pong samples, 64-bit timing extremes, rejected inputs and a 65,536-item sorted/batched stress fixture. Native repository and GPU acceptance remain separate gates.

## Sparse tilemap runtime

The caller-owned `henka_tilemap2d` API stores one tile layer in sorted 16 by 16 chunks, indexed by signed coordinates with floor division across negative boundaries. Zero means empty. Nonzero values are stable caller-resolved tile IDs. The map allocates no memory internally; insertion and removal use bounded caller-supplied chunk storage with a maximum of 4096 chunks. Empty chunks are reclaimed for reuse, including after rectangle erasure.

Single-cell edits and rectangle painting/erasure are supported. Rectangle operations preflight new chunk requirements and reject capacity failures before changing existing cells. A query returns deterministic row-major occupied cells within a bounded rectangle, with count-only and no-partial-write capacity discovery. The maximum rectangle operation is 65,536 cells. The world-to-cell conversion uses floor semantics and rejects invalid sizes or unrepresentable coordinates. Eight-neighbor same-ID adjacency masks include diagonals only when both adjacent cardinals connect, including across chunk boundaries. This is an autotile connectivity primitive rather than a complete terrain-rule or variant selection system.

The standalone `henka_tilemap2d_tests` fixture exercises a 256 by 256 filled region spanning 256 chunks, a distant isolated cell, negative coordinates, boundary adjacency, transactional failure, deterministic query order and chunk reclamation. Graphics submission, tile asset registry, scene persistence, undo/redo, collision, streaming and editor painting tools remain separate integration gates.

## Continuous planar collision and character movement

The headless `henka/physics2d.h` API provides swept axis-aligned box motion against up to 4096 caller-supplied static boxes, collision masks, one-way platforms and trigger queries. It uses double-precision slab intersections, deterministic impact tie breaking, at most two blocked axes and outward rounding at contacts. Initial solid penetration is rejected; position and controller outputs are published only after successful movement. Box and circle overlap queries return input-order IDs; circle support is a query shape, not a simulated rigid body. Static boxes are supplied by the caller with unique nonzero IDs. No broadphase, dynamic pair solving, joints, slopes or angular simulation is implied.

The fixed-tick character API supports platformer gravity, terminal velocity, acceleration, jump buffering and coyote ticks, one-way drop-through, ground/ceiling/wall contact flags, and top-down normalized directional targets with sliding and facing. Applications must supply the position from their canonical scene-transform authority and run a fixed tick; the controller retains only velocity and gameplay state. No second transform is stored. Runtime integration with scene writer ownership, editor, tile collision and persistence remains open. The standalone regression suite covers high-speed sweeps, one-way traversal, trigger queries, rejected-input preservation, 421 controller ticks and normalized movement.
