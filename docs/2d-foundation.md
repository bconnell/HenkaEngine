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

## Chunk-local rectangle edits and release diagnostics

Rectangle fill now locates each intersecting chunk once and updates only its clipped local cells, retaining complete capacity preflight, sorted storage and empty-chunk reclamation. The 65,536-cell acceptance fixture retains every original assertion but reports the exact failing operation, rather than collapsing them into one boolean. A mixed-boundary differential fixture compares the optimized fill, partial erase and overwrite with the single-cell reference path. The hosted Release failure was not reproduced in a standalone GCC harness of the original algorithm; the exact Windows result remains required. This candidate does not claim the Release failure is resolved until verified.

## Release rectangle preflight follow-up

Windows Release run 47877410940, job 146832722677, identifies the original maximum-area negative-origin fill as the first failing operation, with zero committed chunks. This localizes the failure to rectangle validation or capacity preflight; it does not establish the exact return code or compiler cause. Use explicit dimension and signed endpoint bounds, floor division without signed remainder correction, and an exact rectangular chunk footprint minus occupied overlap. The mutation path still runs only after full capacity preflight. Keep the original stress assertions and add positive-origin maximum-area, exact-capacity, one-short, oversized and full-capacity repaint cases. Print the failing return code and input if the original fill fails again. Hosted Release acceptance remains required; no compiler bug is asserted.
