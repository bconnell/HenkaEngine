# 2D Runtime Foundations

**Status: Foundation**

Henka provides bounded 2D runtime systems on its canonical scene architecture. The 2D world uses the XY plane and orthographic camera helpers. The current systems are useful building blocks, but they do not yet form a complete 2D game-development workflow.

## Coordinate and sprite geometry

The 2D plane uses positive Y upward and positive Z toward the camera. The conversion API maps planar position, scalar Z rotation, positive planar scale, and depth to the canonical scene transform. It rejects off-plane rotation and non-unit Z scale rather than silently projecting them. Angles are radians in [-pi, pi]; positions and depth are bounded to one million units; planar scale is bounded from 0.0001 to 10,000. The canonical scene admits that same planar scale domain. A scene transform or hierarchy edit that would invalidate a bound sprite is rejected before publication.

Sprite geometry uses a bounded pixel rectangle within an atlas, up to 16,384 pixels on each axis, and pixels-per-unit from 0.0625 to 4,096. A normalized top-left pivot and horizontal/vertical artwork flips are supported. Geometry is emitted as four counter-clockwise vertices and six indices without allocation. UVs address texel edges, so atlas padding and filtering remain the caller's responsibility.

## Camera and sprite preparation

The 2D runtime operates on the canonical camera with an orthographic XY view. Helpers cover resize, world/framebuffer conversion, pixel-delta panning, cursor-anchored zoom, integer zoom, pixel-alignment math, bounds fitting, follow smoothing, dead zones, look-ahead, and parallax. Applications choose the operation order. Pixel alignment is a mathematical helper and does not guarantee pixel-perfect GPU projection or DPI behavior.

Atlas clips use stable caller-owned region keys, integer frame durations, and explicit ticks. Sampling supports one-shot, loop, and ping-pong playback without duplicated endpoints. It uses no hidden clock or allocation.

CPU sprite preparation validates transforms, atlas regions, resource keys, and tint before writing output. It produces transformed quads, culls hidden or transparent sprites and items outside the viewport or clip depth, and sorts by layer, order, depth, entity identity, and submission order. Adjacent compatible texture/material items may share a batch without changing painter order.

## Scene sprites and rendering

Scene entities can own sprite data using the canonical scene lifecycle. Sprite state participates in visibility, render enablement, clone, deletion, and slot reuse. Sprite document records persist supported atlas, geometry, appearance, and ordering data; the document projection rejects unsupported gameplay components rather than dropping them.

The dedicated renderer consumes an explicit one-shot ordered sprite submission. It renders that 2D submission in place of the 3D scene for the frame, before normal UI; it is not an automatic 2D/3D compositor. The path supports bounded draw batches and RGBA8 texture bindings. Its supported material path is unlit.

## Tile layers and terrain

A tile layer stores stable, caller-resolved tile IDs in sparse 16-by-16 chunks with signed coordinates. The bounded map supports up to 4,096 chunks and coordinates within one million cells of the origin. Zero represents an empty cell. Chunk storage is caller-owned.

Cell edits and rectangle paint/erase operations validate their capacity before mutation. A rectangle operation is limited to 65,536 cells. Queries return occupied cells in deterministic row-major order and support count discovery without partial writes.

H2TM v1 is the bounded little-endian tile-layer file format. It stores occupied cells with signed coordinates and nonzero tile IDs. Decode validates the complete payload before replacing the live layer.

### Tileset metadata and terrain rules

H2TS v1 stores the uniform atlas grid, a deterministic terrain seed, sparse collision overrides, and bounded terrain-variant rules. Runtime material and texture keys are resolved separately. The tile navigation helper finds deterministic shortest cardinal routes in a caller-bounded rectangle; it is point-agent routing, not swept-body clearance or dynamic avoidance.

## Canonical tile layer payload

H2TM v1 stores a sparse layer as a versioned little-endian payload. Its occupied-cell records have signed X/Y coordinates and stable nonzero tile IDs in deterministic order. Decode rejects malformed, truncated, trailing, duplicate, unsorted, out-of-range, or insufficient-capacity input before replacing layer state. This is a tile-layer payload, not complete scene persistence. The owned H2TM file loader validates the complete payload, measures distinct occupied chunks, and allocates storage from the measured content rather than a preview-specific fixed buffer.

Tile definitions map stable tile IDs to atlas regions and optional static collision metadata. Render and collision adapters validate definitions and output capacity before publishing items. Terrain variants evaluate required and forbidden neighbor masks across chunk boundaries, use deterministic weighted selection, and keep visual tile selection separate from canonical terrain and collision state.

Reversible tile edit commands capture before/after values and reject stale or invalid commands before mutation. The caller owns history policy. Optional tile-asset tools provide an experimental authoring path.

## Animation

The runtime supports atlas clips, fixed-tick sampling, frame and completion events, and state graphs with stable state IDs and bounded transitions. A step evaluates at most one graph transition at the beginning of a tick, then advances the selected clip. Event dispatch and time ownership remain with the caller.

HAG2 v1 stores bounded animation graph definitions. The optional graph/timeline workbench supports editing and bounded undo history, but remains an experimental authoring surface rather than a complete production animation workflow.

## Movement and physics

The planar controller provides swept axis-aligned box movement against up to 4,096 caller-supplied static boxes, collision masks, one-way platforms, and trigger queries. It supports platformer and top-down movement behavior with bounded caller-owned state.

A separate convex rigid-body world supports fixed-step simulation, bounded body and joint types, scene linkage, and H2PW checkpoints. It has explicit transform ownership and must not compete with another system to publish the same entity transform.

### Portable physics checkpoints

H2PW v4 stores a bounded portable physics-world checkpoint and continues to read v1-v3. The format uses explicit fields rather than platform structure layout or native pointers; decoding validates the complete payload before publishing state. It is a physics-world checkpoint, not a complete scene save.

## Scene and editor integration

The HSCN v28 scene document persists supported planar sprite, group, tile-layer and tileset references, player/controller and physics-world bindings, camera and parallax settings, lighting, particle, and animation data. The 2D presentation projection resolves supported assets into an independent scene; tile layers and passive animation require the project-root creation path. Unsupported source components are rejected rather than silently dropped. Tile projections grow snapshot storage with actual occupied cells and use the shared Scene Document object and renderer frame capacities rather than separate layer and cell quotas. The existing tile codec and physics obstacle limits remain in force. The projection is presentation-only: authored player settings are inert there, and the preview and workbench executables remain opt-in tools rather than standard editor modes.

The 2D capability remains at Foundation maturity. The standard editor does not yet provide a complete integrated sprite and tile-layer authoring workflow, and 2D behavior is not fully orchestrated through normal Game Authoring Play. General 2D/3D composition and complete external-project/package acceptance for 2D remain open.

See [Current Capabilities](current-capabilities.md#2d), [2D animation assets](animation2d-asset.md), [Physics](physics.md), and the [Engine Completion Matrix](engine-completion-matrix.md) for the current supported scope.
