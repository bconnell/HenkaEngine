# 2D foundations

Henka includes reusable 2D building blocks for XY transforms and sprite geometry, orthographic camera math, timed atlas clips, CPU sprite preparation, and sparse tilemap data. These APIs are foundations; they do not yet provide a complete first-class 2D game creation and runtime workflow.

## Coordinate and sprite geometry contracts

The initial plane is XY, positive Y up and positive Z facing the camera. The value conversion API in henka/scene2d.h maps scalar Z rotation, positive planar scale, position, and depth to the existing canonical scene transform. It refuses off-plane rotations and non-unit Z scale rather than silently projecting them. Angles are radians in [-pi, pi], positions and depth are within one million units, and planar scale is in [0.0001, 10000]. Quaternion sign is irrelevant; the two representations of a half turn are equivalent. Applications still use the canonical scene entity transform setter. This API does not yet enforce a scene-wide plane or parent constraints.

Sprite geometry accepts a bounded pixel rectangle within an atlas (up to 16384 pixels per axis), pixels per unit from 0.0625 to 4096, a normalized top-left pivot, horizontal and vertical artwork flips, and the texture vertical-flip upload convention. It returns four counter-clockwise XY vertices and six indices without allocation. UVs address texel edges; suitable padding and filtering are needed to avoid atlas bleed. No independent scene identity or resource ownership is introduced.

The graphical client exposes henka_sprite2d_create_mesh in henka/sprite2d.h, using the existing mesh uploader. Callers own the mesh and can assign it with a compatible unlit material and texture to an existing entity. This compatibility path does not provide dedicated 2D rendering, stable sprite asset identity, automatic sprite-component persistence, or graphical authoring.

## Orthographic camera and sprite preparation

The public runtime API in henka/scene2d_runtime.h operates on the canonical camera using an unrolled orthographic XY view. It supports resize, world/framebuffer conversions, pixel-delta pan, cursor-anchored zoom with limits, integer zoom and pixel-alignment math for odd and even framebuffer sizes, bounds that center undersized worlds, exponential follow smoothing, dead zones, velocity look-ahead, and independent parallax factors. The caller composes these operations in the desired order. Pixel alignment is a mathematical helper, not a guarantee of pixel-perfect GPU projection or DPI behavior. It requires initialized camera clip and movement fields and framebuffer dimensions rather than logical window coordinates.

Atlas clips use caller-owned stable region keys, variable integer frame durations, and explicit absolute ticks. Sampling supports one-shot completion, looping, and ping-pong without duplicated endpoints, and reports elapsed frame ticks and direction. There is no hidden clock, allocation, event dispatcher, or persisted playback component.

The CPU preparation path validates canonical world transforms, atlas regions, resource keys, and tint before emitting output. It generates transformed quads, culls rotated bounds, clip-depth misses, hidden sprites, and zero-alpha sprites, then orders by layer, order, depth, entity ID, and submission index. It groups only adjacent matching texture/material keys, preserving painter order. The caller supplies disjoint input and output arrays sized for at most 65,536 items. This is CPU render preparation, not GPU submission. Actual graphics submission, blending, clipping, stable asset resolution, scene-owned components, and persistence remain open.

## Sparse tilemap data

The caller-owned henka_tilemap2d API stores one tile layer in sorted 16-by-16 chunks, indexed by signed coordinates with floor division across negative boundaries. Zero means empty; nonzero values are stable caller-resolved tile IDs. The map allocates no memory internally. Insertion and removal use bounded caller-supplied chunk storage with a maximum of 4096 chunks. Empty chunks are reclaimed for reuse, including after rectangle erasure.

Single-cell edits and rectangle painting/erasure are supported. Rectangle fills preflight the exact intersecting-chunk footprint and reject capacity failures before changing existing cells. The maximum rectangle operation is 65,536 cells. Queries return deterministic row-major occupied cells within a bounded rectangle, with count-only and no-partial-write capacity discovery. World-to-cell conversion uses floor semantics and rejects invalid sizes or unrepresentable coordinates. Eight-neighbor same-ID adjacency masks include diagonals only when both adjacent cardinals connect, including across chunk boundaries. This is an autotile connectivity primitive, not a complete terrain-rule or variant-selection system.

Graphics submission, tile asset registry, scene persistence, undo/redo, collision, streaming, and editor painting tools remain separate integration work.

## Validation and remaining scope

The standalone henka_scene2d_tests target covers transform conversions, quaternion sign, invalid-input preservation, atlas-region bounds, winding, pivots, and UV flips. The henka_scene2d_runtime_tests target covers world/screen round trips, odd/even pixel alignment math, anchored zoom, bounds/follow behavior, clip timing boundaries, rejected input preservation, and bounded sprite ordering/preparation. The henka_tilemap2d_tests target covers 65,536-cell fills at negative and positive origins, exact and insufficient chunk capacity, oversized rectangles, full-capacity repaint, distant sparse edits, negative coordinates, chunk-boundary adjacency, transactional capacity failure, deterministic query order, chunk reclamation, and mixed-boundary fill/erase/overwrite behavior against single-cell edits.

## Deterministic animation boundary events

The runtime now enumerates frame entries and one-shot completion over an explicit half-open elapsed interval (previous tick, current tick]. The sample and event paths share the same clip schedule. Loop wraps and ping-pong direction changes follow the original sampling convention; one-shot completion retains the final frame. Starting playback is a separate sample at tick zero. Exact count discovery uses complete periods and bounded partial scans even at UINT64_MAX. Actual output is capped at 65,536 events, with no partial writes on capacity failure. Callers control dispatch, clocks, and resource lifetime; no persisted animation controller or authoring surface is claimed. Tests cover an independent tick-by-tick sample oracle, partition invariance, completion, reverse traversal, capacity preservation, invalid inputs and maximum timestamps. Hosted validation is pending.

These tests establish the declared API and data-structure behavior. They do not establish a dedicated 2D GPU renderer, scene-owned sprite/tilemap persistence, undoable editor authoring, 2D physics or controllers, packaged game workflow, or GPU/DPI pixel-perfect output.
