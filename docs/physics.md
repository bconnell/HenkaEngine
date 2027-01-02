# Rigid-Body Physics

Henka Engine includes a scoped 3D rigid-body physics v1 layer for small runtime scenes and engine testing. This document describes that 3D domain. A separate bounded 2D physics domain provides swept controllers, convex rigid bodies, joints, explicit checkpoints and exclusive canonical scene linkage; its contracts and limits are in [2D foundations](2d-foundation.md). The two physics domains must never compete to publish the same entity transform.

## Supported Behavior

### Supported shape pairs

The bounded v1 collision dispatcher supports the following pairings. Planes,
heightfields, and triangle meshes are static-only; a pair containing two
static-only shapes is not evaluated as a runtime contact pair.

| First shape | Sphere | Upright capsule | Axis-aligned box | Plane | Bounded static heightfield | Bounded static triangle mesh |
| --- | --- | --- | --- | --- | --- | --- |
| Sphere | Supported | Supported | Supported | Supported | Supported | Supported |
| Upright capsule | Supported | Supported | Supported | Supported | Supported | Supported |
| Axis-aligned box | Supported | Supported | Supported | Supported | Supported | Supported |
| Plane | Supported | Supported | Supported | Static-only pair not evaluated | Static-only pair not evaluated | Static-only pair not evaluated |
| Bounded static heightfield | Supported | Supported | Supported | Static-only pair not evaluated | Static-only pair not evaluated | Static-only pair not evaluated |
| Bounded static triangle mesh | Supported | Supported | Supported | Static-only pair not evaluated | Static-only pair not evaluated | Static-only pair not evaluated |

Runtime creation and body-type changes reject non-static plane, heightfield,
and triangle-mesh colliders without changing the existing world. This keeps
the static-only matrix explicit rather than routing those cases through an
approximation.

The public physics API provides:

- physics worlds with gravity and deterministic fixed-timestep stepping
- static bodies that collide without responding to force
- dynamic bodies driven by gravity, force, impulse, damping, and collision response
- kinematic bodies driven by assigned velocity; gravity and forces do not drive them
- angular velocity and torque integration
- world-point impulses on dynamic spheres, oriented boxes and compounds, using the same shape-specific inverse inertia as native constraints
- transactional reset of an explicit nonempty set of unjointed dynamic bodies to authored initial transforms, clearing their own velocities, forces, traversal and warm impulses without resetting unrelated simulation; invalid IDs, duplicate ownership, joints or allocation failure reject before publication. The last completed-step event/contact observations remain available until the next ordinary step.
- material restitution, static friction, dynamic friction, linear damping, and angular damping
- sphere, upright capsule, axis-aligned box, plane, bounded static heightfield,
  and bounded static triangle-mesh colliders
- layer and mask filtering
- trigger overlap reporting without physical response
- collision and trigger enter, stay, and exit events
- raycasts against every supported collider shape, including bounded heightfield
  traversal and bounded triangle-mesh traversal
- optional links from physics bodies to real scene entities. The link is
  borrowed, but the body keeps the scene storage valid until the body or its
  world is destroyed. Destroying the scene first retires its entity data
  immediately, prevents further scene writes, and reports the body link as
  absent until the physics owner releases it.
- linked bodies can explicitly sample a live linked entity's effective world
  transform before simulation with `henka_physics_body_sync_from_scene`. The
  operation updates the current runtime transform without changing the reset
  transform or writing the scene; callers choose whether the explicit move
  clears accumulated velocity.
- a bounded public character-controller foundation backed by a real dynamic
  upright capsule body, with planar velocity limits, configurable airborne
  control, grounded jump queuing, and configurable slope-aware grounding,
  ground-normal reporting, explicit
  teleport/repositioning, contact-aware planar sliding against blocking
  contacts, and prepare/synchronize integration around the shared fixed-step
  world
- debug-shape and contact data for truthful runtime visualization
- transform validation that rejects non-finite and collapsed scale components
- physics allocations included in Henka's debug memory accounting
- atomic fixed substeps whose allocation failures retain the prior valid world
- selective contact and pair-history removal when a body is destroyed, with one EXIT event per active removed pair and unrelated queued events preserved

Heightfields are created with `henka_physics_collider_heightfield`. The source
array is borrowed only for the create or replacement call; the body copies and
owns the signed millimeter samples. Version 1 accepts static, identity-oriented
heightfields with at least a 2 by 2 grid and a bounded 4096 by 4096 dimension.
Sphere, upright capsule, and axis-aligned box contacts use deterministic
bounded corner/support queries, derive terrain normals from neighboring
samples, and honor the normal layer/mask filters. Raycasts use a bounded
cell-sized march and fail closed when
the requested range cannot be covered by the traversal budget. Replacement
copies the candidate before releasing the prior field, so invalid input or
allocation failure preserves the last valid collision representation.

Triangle meshes are created with `henka_physics_collider_triangle_mesh`. The
source vertex and index arrays are borrowed for the create or replacement call;
the body copies and owns them after bounded validation. Version 1 limits meshes
to `HENKA_PHYSICS_MAX_TRIANGLE_MESH_VERTICES` vertices and
`HENKA_PHYSICS_MAX_TRIANGLE_MESH_INDICES` indices. Static triangle meshes
support contacts with dynamic or kinematic spheres, upright capsules, and
axis-aligned boxes, plus raycasts. Mesh/mesh and dynamic or kinematic mesh
bodies are outside this boundary. The explicit Physics API also remains available. HSCN v35 supports static source-triangle collider selection for root, unmodified native HAMS geometry. HSCN v37 additionally represents a native material-metadata reference on that same object; Scene Document only validates the structural reference, while the native project owner checks the exact decoded canonical v3 sidecar for material-only ownership and matching renderer identity. The native sidecar loader rejects repeated physical settings keys, including identical repeated values. Modifier recipes, editable paint layers, applied paint, rigs, skin binding and animation are rejected for this bounded combination. The editor offers that shape after Oriented Box for eligible objects, using a saved canonical material-only checkpoint hint for metadata-bearing meshes without loading files during inspector redraw. The project owner revalidates the current sidecar at commit and Play; body type and trigger remain fixed while this shape is selected. Play resolves the regular confined file, exports the exact native indexed triangles, and publishes a physics-owned copy. Missing, invalid or unsupported sources fail Play transactionally. Modified/rigged/layered sources, parented meshes, dynamic meshes and mesh triggers remain outside this authored scope. Tests preserve a genuine surface gap, verify copied geometry after the source files are removed, and exercise actual Play start, failed-source rollback, support versus falling through, and Stop restoring authored poses.

Capsules are created with `henka_physics_collider_capsule`. The supported v1
capsule is upright on the world Y axis, uses a radius and cylindrical
half-height, and supports sphere/capsule, capsule/box, capsule/plane,
capsule/heightfield, and capsule/static-triangle-mesh contacts plus raycasts.
An upright rotation around the Y axis is accepted; tilted capsule transforms
are rejected rather than treated as a different shape. Nonuniform horizontal
scale uses the larger X/Z scale for a conservative bounded radius. Scene
Document physics authoring supports sphere, axis-aligned box, upright capsule, and explicit oriented-box
shapes. Runtime heightfield authoring remains an explicit Terrain path and is
not implicitly serialized by the Scene Document bridge.

The broadphase currently iterates body pairs directly, which is appropriate for the small sandbox scene and deterministic tests.

Body IDs are monotonic within a world. Destroying a body cannot make its stale ID refer to a later body that reuses the same storage slot. Destruction reserves space for all required EXIT events before changing live state, then removes only contacts and current/previous pairs involving that body. Existing queued events remain available until the next simulation step, including events for unrelated pairs; the appended EXIT events appear once and are not repeated by the next step. Survivor `colliding` and `grounded` flags are recomputed only when the survivor had a contact with the destroyed body.

Each fixed substep builds a complete candidate using scratch body, contact, pair, and event arrays. Linked scene transforms are preflighted and published as one allocation-free scene transaction before the candidate replaces the live world. The live world is replaced only after integration, collision response, event classification, and linked-scene publication all succeed.

Failure results are:

- `HENKA_ERROR_OUT_OF_MEMORY` when candidate or synchronization storage cannot be allocated;
- `HENKA_ERROR_NUMERIC_RANGE` when a finite calculation cannot produce representable, contract-valid body, collider, contact, or response state;
- `HENKA_ERROR_LIMIT` when linked-scene revision capacity is exhausted.

For the failed substep, any failure releases candidate storage, preserves that substep's prior live arrays and accumulator, and leaves its linked-scene publication unchanged. Callers may correct the input state or restore scene revision capacity and retry. The numeric boundary follows representable engine state and collider validity. It does not use an arbitrary gameplay-scale limit. In a catch-up update, each successful substep commits independently; if a later substep fails, the earlier results remain committed, including their linked-scene publications, and the remaining accumulated time can be retried. Invalid or removed links are ignored safely because they no longer identify a live scene entity.

## Sandbox Physics QA

The sandbox panels open automatically on startup and reset-style launches, and `Physics QA` is reachable from the Tools area. Starts have no selected physics body until you select one. Simulation remains opt-in until you use `Enable` or `Reset Demo`.

The QA view provides real controls for:

- enabling the demo
- pausing, resuming, and advancing one fixed step
- resetting the demo bodies to their test starting positions
- toggling gravity
- toggling collider and contact overlays
- changing the selected linked body's static, dynamic, or kinematic type
- making a supported selected body Dynamic and running gravity for quick drop tests
- applying upward or camera-forward impulses to a selected dynamic body
- clearing selected-body velocity
- raycasting from the camera

The selected authored object's Physics control cycles through Static, Dynamic,
and Kinematic. The change is committed through the Game Authoring and Scene
Document path; Dynamic bodies receive a default mass when needed.

Body-type behavior is intentionally explicit in the UI:

- Static bodies do not move from gravity, forces, or impulses.
- Dynamic bodies fall and respond to gravity, forces, impulses, contacts, friction, restitution, and damping.
- Kinematic bodies do not fall from gravity and move only through explicit tool or code movement.

The demo links existing generic sample objects to bodies: the ground is a plane, the cubes use AABB colliders, the marker uses an upright capsule collider, one sample is a static obstacle, and one sample is a trigger volume. Collider debug lines come from the same collider data the solver tests, are clipped to the Scene View, and are not selectable scene objects. The visible ground uses a finite floor surface and grid; selecting it shows one bounded floor indicator. Infinite plane bounds are not shown.

The packaged Sandbox also provides an opt-in `--physics-smoke-test` command. It
uses the production scene initialization path and six real scene-linked bodies
to exercise static, dynamic, and kinematic body types, including an upright
capsule collider, fixed-step motion, collision and trigger events, a
camera-style raycast, and world reset. It also creates bounded heightfield and
triangle-mesh physics worlds to exercise heightfield contact and raycast
traversal plus dynamic and kinematic sphere, upright-capsule, and
axis-aligned-box triangle-mesh contacts, plus kinematic sphere, upright-capsule,
and axis-aligned-box contacts against a plane and a bounded flat heightfield,
then
creates a bounded real Scene Document and Play session to exercise
character-controller movement, jump, scene-link synchronization, and stop-time
restoration. The command exits after reporting the complete scenario and does
not restore unrelated showcase authoring sources or save local Sandbox settings.
Packaged validation also runs `--capture-physics-view wide rendered
<output-directory>`. That opt-in command uses the same real scene objects and
Physics world to produce a filled rendered frame with the bounded
collider/contact overlay and a `PHYSICS_CAPTURE_READY` body-state marker.

Physics simulation writes linked-body transforms to the real scene entities.
The character controller's optional live scene/entity link uses this same
production path after creation, teleport, and successful fixed steps. A
destroyed, stale, or replaced linked entity is ignored and cannot receive
controller writes. Before each prepared controller step, a live linked entity
is sampled through `henka_physics_body_sync_from_scene`, so a parent move is
consumed before physics advances while the controller's reset transform stays
unchanged. Editor-style transforms continue to use the Action API and
synchronize their linked body so gizmos and Transform QA remain usable.

Scene Documents persist the supported authored Physics configuration for
enabled sphere, axis-aligned box, upright capsule, and explicit oriented-box bodies: body type,
collider offset, shape dimensions, trigger state, mass, material values, and
layer/mask filters. Load
applies those values transactionally to the authored scene, and Play
materializes them into a fresh transient physics world linked to the real
scene entities. Runtime body state such as transforms, velocities, contacts,
and events is not saved. Runtime heightfield bodies remain an explicit Terrain
path and are not implicitly serialized by the Scene Document bridge.

## Current Limits

- The axis-aligned box remains the default box shape. Oriented boxes are a separate runtime and HSCN v32 authored shape. Their half extents are local and scale with the object. The existing collider offset is world-space, not an offset that rotates about a hinge. The editor mesh-bound AABB proxy remains separate; Play materializes the exact authored OBB. Compound bodies and 3D joints remain transient runtime authoring, not HSCN components.
- Integration validates acceleration, damping, velocity, position, angular delta, and quaternion state before commit. Collision geometry, contact normals, penetration, contact points, impulses, friction, and positional correction are likewise required to remain finite and representable.
- Triangle meshes are bounded static colliders. They support sphere, upright
  capsule, and axis-aligned box contacts plus raycasts. Mesh/mesh,
  dynamic or kinematic mesh bodies, and arbitrary concave Scene Document
  authoring remain outside the supported boundary.
- The character controller uses an upright capsule and requires world CCD for swept motion. It supports contact-aware sliding, configurable walkable slopes, optional step/ground-snap and tangent-slope traversal on supported static and translating kinematic surfaces, and bounded kinematic support inheritance; arbitrary dynamic-platform traversal is outside this scope. Vehicles, cloth, soft bodies, fluids, and ragdolls are not supported.
- 3D continuous collision is opt-in. The current bounded translation, static-mesh/heightfield, and certified angular paths are described below; default simulation remains discrete. Arbitrary rotational sweeps and general rotating-contact behavior remain unsupported. The separate 2D domain provides bounded swept collision and conservative advancement.
- Runtime body state such as transforms, velocities, contacts, and events is
  transient and is not saved. Supported authored sphere, box, and capsule Physics
  configuration is persisted through the Scene Document and materialized for
  Play as described above.

Manual desktop QA remains necessary for judging collision feel, debug overlay clarity, and how physics interaction feels beside viewport tools.

## Primitive continuous collision mode

An explicit world opt-in uses relative translational casts for existing sphere, upright capsule, AABB and static plane pairs. Rounded Minkowski cores use a monotone distance derivative and earliest-entry search; box pairs use exact slabs. The fixed tick integrates forces once, advances all moving bodies to the earliest blocking impact, uses the existing impulse/friction response, then advances the remainder. Nonblocking swept triggers and prescribed-body contacts are observed only over actual traveled segments. Events preserve the existing tick observation history; final contact queries include touching primitives. The existing transaction publishes scene poses only after success. Its reusable traversal workspace grows with the world's allocated body capacity, without a fixed body-slot ceiling; workspace allocation failure rejects the candidate without publishing it. The impact and surface-visit budgets remain explicit and bounded, and exhaustion refuses the whole fixed step. Static triangle meshes and sampled heightfields are covered by the follow-on sweeps below. Angular sweeps, oriented boxes and gameplay-specific stepping use the separate extensions described below. Default world behavior remains discrete. Native Debug and Release regression execution has passed; dedicated packaged CCD interaction and representative performance acceptance remain outstanding.

Dynamic spheres now use the shared angular contact row against other spheres and stationary axis-aligned boxes, planes, or triangle meshes. The row samples the velocity at the actual spherical radius, independent of penetration depth, uses solid-sphere inertia and Coulomb friction, and applies equal/opposite linear and angular impulses. This avoids damping a freely rolling sphere solely because its center translates. Legacy capsule and dynamic AABB response remains unchanged; this is not a rolling-resistance, deformable-cloth, or arbitrary-contact simulation. Regression fixtures compare pure rolling and the analytic five-sevenths sliding-to-rolling speed at 60/240 Hz with both body orders, discrete/CCD, and shared global contact solving. Finite triangle closest-point response now includes the BC-edge Voronoi region, eliminating face-plane phantom witnesses outside triangle bounds. The blocking CCD path reuses the existing indexed coplanar sphere-seam proof at the actual impact pose, preserving boundary, unwelded, nonmanifold and creased edges. Regression sources cover both triangle windings, positive finite-edge witnesses, missing exterior contact, and a rolling sphere crossing an indexed seam without impact-budget exhaustion. A conservative whole-mesh vertex-bounds proof rejects disjoint sphere contacts and primitive CCD sweeps before detailed triangle traversal. It uses the existing world vertex transform, includes sweep and contact skin, and falls through on overlap or uncertainty. The detailed triangle-visit budget and failure atomicity remain unchanged. The baseline CCD impact-batch allowance now scales linearly with actual live dynamic spheres; the original 32-batch guard remains for consecutive nonadvancing time and single-sphere worlds. A dense 16-sphere rack reproduces the prior limit during normal time-separated impacts and validates continued exact time-ordered motion. A gravity-sized normal impact of a dynamic sphere on a static triangle support suppresses only restitution attributable to one fixed gravity step, preventing perpetual rest bounce; faster impacts, sphere/sphere contacts, and horizontal impacts retain authored restitution. Tests cover 60/240 Hz, both direct and global contact paths, and a fast rebound. Spherical mesh impact grouping now keeps the exact earliest timed blocker normal rather than a near-aligned skin-edge witness; indexed seam suppression retains its existing topology proof. A separate unwelded finite edge reproduces the former zero-time stall and verifies forward motion without weakening the stagnation guard. Regression also covers a large disjoint mesh workload and a genuine nearby wall that must still block.

The same primitive cast is available as a read-only body-against-body query and nearest-world sweep. Both apply reciprocal filters, support optional triggers, return outward obstacle normals and reject unsupported matching geometry rather than fabricate a clear path. Exact ID ties are stable. A swept bounding-box rejection prunes disjoint rounded pairs before refinement; extreme relative magnitudes that cannot resolve the feature size return a numeric error. Final primitive contact queries use a small 0.00001-unit skin to tolerate the float publication of an exact TOI. Regression sources cover high-speed wall impacts for all three primitive shapes, a trigger before a wall versus a hidden trigger behind it, relative sphere restitution, event uniqueness and sustained capsule support on a plane.

### Physics performance measurement

The optional `henka_physics3d_benchmark` CMake target runs headless sparse discrete and continuous worlds at 64, 256 and 512 bodies, plus repeated thin-wall impacts with a sphere, upright capsule and axis-aligned box. It checks contact and trigger behavior and tracked allocation balance. Build the target explicitly with `cmake --build <build-directory> --config Release --target henka_physics3d_benchmark`; execute the resulting benchmark from a writable working directory. Sample sizes are workload fixtures, not engine limits. Reported elapsed step times exclude setup and resets, and do not represent complete game-frame costs.

The sphere-pair rejection path uses the existing scaled radii and collider centers and rejects only when a stationary relative axis proves separation. The nonblocking CCD pass is unnecessary when neither triggers nor kinematic bodies are present. Other shape pairs and uncertain cases retain the existing collision path. A reusable interval index now enumerates potential sphere pairs using conservatively padded swept bounds and a balanced sorted interval tree. Other collider types retain unbounded entries, ensuring the original collision path handles them. Candidate slots are visited in canonical order, and storage grows linearly with the active body count rather than the number of possible pairs. The index is rebuilt after each resolved CCD impact. Legacy final-contact response can move a body, so the remaining traversal switches immediately to the exact direct path after a solid response. Small worlds or unavailable index storage also use direct traversal. Dense overlaps and unsupported shape pairs can still require quadratic work; native regression and comparative performance acceptance remain outstanding.

### Static triangle mesh sweeps

Continuous mode and both body sweep queries also cover existing static triangle meshes. Sphere/capsule casts refine the convex segment-to-triangle distance using the existing closest-feature routine; box casts intersect time intervals on the 13 triangle/AABB separating axes. Geometry is traversed with swept bounds and a shared fixed tick/query budget of 262,144 triangle visits. Blocking casts ignore separating or tangential initial triangle contacts, so resting on one triangle cannot hide a later blocking triangle in the same mesh. Final contact fallback supports exact touching with the existing contact skin. Budget or numeric failure aborts the fixed-step candidate or query; no geometry is silently dropped. Heightfield CCD uses the distinct sampled support surface described below, not the mesh triangle surface. Native regression sources cover a thin static mesh wall against all three supported moving shapes.

The existing 3D character controller participates automatically when its caller opts the shared world into CCD; it still uses prepare, one world fixed step, and sync, with no extra scene transform writer. Regression sources exercise the actual linked controller against a thin AABB and static mesh, high-speed tangential travel, and exact scene synchronization. An elastic two-wall test intentionally exhausts the impact budget, compares the full existing rollback snapshot, then retries with a feasible velocity. Query tests cover rounded-corner near misses, reciprocal filtering and invalid input failure without changing output. These runtime regressions are covered by the native aggregate test suite. Dedicated packaged CCD interaction proof remains outstanding.

## Integrated regression baseline and implementation milestones

The December 31, 2026 [Windows CI baseline](https://github.com/bconnell/HenkaEngine/actions/runs/52994512602),
merged at `6c004ecab7df09302c07d17c21f385e097428e2d`, passed the registered
`henka_tests` aggregate (including the runtime constraint, heightfield CCD,
oriented-box, compound, contact manifold, warm-start, simultaneous-impact,
character step/snap and kinematic-platform cases), dedicated physics/controller
and Game Authoring suites. The headings and descriptions below preserve the
implementation milestones and their original scoped acceptance boundaries.
Historical references to pending native execution do not mean that registered
integrated tests are still unrun. General angular rolling/resting convergence,
full graphical authoring/persistence for compound bodies and joints, packaged
production scenarios, and measured physical-device performance remain open.

## Staged runtime constraints

The runtime world owns up to 64 stable-ID distance, damped spring, fixed, hinge and slider joints. Local anchors participate in point velocity and effective mass through angular Jacobians. Fixed and slider joints preserve the captured relative orientation; a hinge aligns its two local axes but leaves twist free; a slider constrains transverse anchor motion and optionally limits signed travel. Springs use a single implicit damped update, while hard rows use 16 bounded sequential velocity iterations before motion. Bias correction is bounded, rather than teleporting linked bodies or projecting them through colliders. Angular rows use sphere inertia and capsule axial inertia, and respect the existing upright capsule and unrotated AABB geometry limits. This is a velocity-level runtime solver, not a fully coupled iterative contact-and-joint solver; contact impulses may introduce joint error corrected on subsequent ticks. No authored persistence, breakable joints, motors or joint editing UI is claimed. Runtime joint configuration survives reset; deleting an endpoint removes only incident joints. Native acceptance pending.

## Staged heightfield CCD

The continuous path traverses the existing bilinear sampled heightfield cell by cell. Within each cell the vertical support gap along linear motion is quadratic; extremum splitting and bounded root refinement detect an interior crossing even if both endpoint gaps are positive. Sphere/capsule center probes and four box footprint probes retain the sampled-normal support thickness; CCD contact normals are the analytic height gradient and each box probe is considered separately (conservative relative to the legacy highest-sample selection). Continuous resting contacts use the same authority. The finite field is not an arbitrary concave solid; unsupported tangent-curvature or discontinuous support conflicts reject the candidate rather than tunnel. Cell visits share the existing surface traversal budget with triangles. The discrete mode is unchanged. Tests cover high-speed falling primitive shapes, resting contact, finite misses and a saddle interior crossing. Native execution pending.

## Staged explicit oriented boxes

A distinct `HENKA_PHYSICS_SHAPE_ORIENTED_BOX` preserves the original AABB contract. Oriented box pairs use 15-axis SAT, including swept interval intersection for fixed orientation. Sphere/upright capsule pairs use convex segment-to-box closest-feature distance in the local box frame; meshes use local-space swept triangle SAT; planes use projected support; terrain uses actual vertex probes within its sampled surface contract. Raycasts use local slab intersection. The existing world transaction and collision events remain authoritative. Orientation is frozen during each translational cast; angular CCD is not yet claimed. Contacts are single representative points, not clipped multipoint manifolds. HSCN v32 Scene Document persistence and the measured Game Inspector shape cycle now admit the explicit OBB shape and exact Play materialization. Native regressions exercise rotated geometry, player capsule contact and failed-candidate cleanup. Broader hinge/compound persistence, angular motion authoring and packaged visual acceptance remain separate.

Oriented boxes use their actual local diagonal inertia tensor transformed to world axes for torque integration, constraint rows and contact-point impulses. Friction includes angular effective mass. Contacts involving an OBB use this response; legacy pairs retain their prior behavior. The new path still uses one representative contact point and does not include gyroscopic integration or full manifold clipping. Tests exercise a rotated thin box ray, swept capsule against that rotated geometry and an analytic box torque/inertia case. Native execution pending.

## Staged compound colliders

One rigid body can carry up to eight local sphere and oriented-box parts. The descriptor owns the bounded part array by value, so body replacement and candidate copying do not borrow caller memory. Positive uniform parent scale avoids implicit shear; the authored volume-weighted centroid must coincide with the parent origin. Child geometry shares the parent's body ID, filters and trigger policy. Pair queries traverse the actual union, retain the earliest blocking/deepest initial witness, and do not fill gaps with a convex hull. Part visits consume the shared CCD surface traversal budget. Rays choose the nearest child surface. Mass is allocated by additive volume (including overlap), with local rotated inertia and parallel-axis terms solved as a full tensor. Parent transforms remain the sole scene authority. Contacts still use a single representative witness per body pair; angular sweeps and persisted authoring remain separate. Native execution pending.

The debug-shape API enumerates actual compound parts with the parent's ID, so consumers can draw the real geometry rather than a hull. The shared surface visit budget also bounds compound pair traversal. Native regression sources cover gap passage, nearest child rays, collision ownership, descriptor copy and rejection, mixed rotated compounds, uniform-scale rejection and analytical parallel-axis inertia.

## Shape-aware instantaneous impulses

The center-impulse API retains its existing linear-only behavior. The
world-point impulse API applies the linear and angular velocity changes
together, deriving the moment from the world application point relative to
the existing collider center. Dynamic spheres use the solid-sphere inertia
\(I=2mr^2/5\) with the scaled collider radius for both torque integration and
point impulses. Oriented boxes and compounds retain their existing local
and full-tensor inverse inertia. Unsupported legacy AABB and upright capsule
point impulses reject without changing state; their existing center impulse
and torque policy are unchanged. Nonfinite or unrepresentable results fail
before publishing either velocity. This operation does not change the pose,
queued forces or torques, or other bodies. It uses the existing body and
contact-cache authority, rather than a second physics world.

Analytic native regression covers sphere torque, scaled sphere point
impulse, center application, world offset, rotated box and compound inertia,
and invalid input rollback. This is not a claim of fully coupled spin
transfer, rolling resistance, or playable recreational games; the legacy
sphere-only contact response remains unchanged.

## Staged conservative angular motion

The opt-in angular mode requires translational CCD. Rotating oriented boxes and compounds advance their actual orientation during each CCD segment, and their contact-point angular velocity participates in impact selection and the existing angular impulse response. A read-only motion sweep also accepts simultaneous translation and a world axis-angle rotation vector. For each interval the actual midpoint geometry is expanded by a conservative bound on linear travel, angular point displacement and float representation error. Clear envelopes certify the entire interval; uncertain intervals are split left-first. The first near-contact interval within the declared 0.0001-unit motion bound yields a conservative witness, not an exact algebraic TOI. A shared 4,096-interval budget, depth 24 and existing surface budget bound work. Ambiguous initial/grazing contacts refuse the candidate unless a separate invariant-gap proof applies. Rotating oriented-box vertex and compound child probes now use a bounded bilinear terrain envelope, with local cell traversal rather than whole-field scanning. This preserves the existing sampled terrain contract, not whole-face terrain collision. Discrete and translation-only modes remain available. The staged angular path is deliberately conservative and not yet a general resting/rolling angular CCD solver. Native acceptance pending.

Regression sources exercise an OBB rotating through a trigger while both endpoint orientations miss, actual compound child arcs with simultaneous translation, filtering, invalid query output preservation, angular-mode lifecycle and failed near-terrain motion preserving the linked scene and body. The enclosing box's diagonal expansion is included in the spatial bound. Native execution pending.

## Staged character step and ground traversal

The existing capsule controller can opt into step height, downward ground snap and constant-speed tangent projection on walkable slopes. The request is staged with the prepared velocity and consumed only by a successful world candidate. Static-only step planning uses a direct obstruction sweep, a current walkable support probe, then real up/forward/down capsule sweeps. Accepted paths consume that tick's intended horizontal displacement once, observe triggers along the accepted path only, and publish through the world transaction. Downward snap uses the actual final pose and nearest walkable support, never a jump. Matching translating kinematic bodies now use a deferred residual-step path after ordinary CCD; dynamic or rotating matching bodies and incident joints retain ordinary CCD only. Distances are bounded by scaled capsule height; defaults remain disabled. Runtime configuration only; scene/editor persistence and native execution pending.

Traversal regression sources exercise a low curb, an obstructing ceiling, an oversized curb, lower-ground snap, jump exclusion, accepted-path-only transient trigger events, linked scene synchronization, configuration rejection and analytic constant-speed slope tangency. Static traversal remains supported; translating kinematic geometry is covered by the final-pose path below. Attached constraints continue through ordinary CCD. Native execution pending.

## Staged 3D Play integration

The existing Sandbox3D Play session accepts stopped-only, value-owned runtime physics overrides: inherited/translation/angular mode selection, controller traversal tuning, bounded OBB/compound geometry overrides on existing authored physics objects, and joint configurations keyed by stable document IDs. The session validates configuration against the bridge before start, resolves runtime body IDs after materialization, and restores its borrowed world's previous CCD settings after body cleanup. Override geometry retains the authored body mass, material, filters and trigger policy. Joint endpoint deletion removes incident runtime joints. Failed start preserves cleanup state for retry rather than dropping owned body identities. These are runtime authoring integration APIs, not persistent scene fields or a completed production graphical inspector. Shared HSCN format changes must be reconciled with the independently staged 2D schema before new persistent fields are published. Native execution pending.

The Play lifecycle regression sources cover legacy and continuous-mode controller sessions, runtime geometry overrides, actual child debug identities, joint endpoint resolution, invalid replacement preservation, Play-only configuration, stop cleanup and restart with newly allocated body IDs. The Scene Document remains unchanged. Native execution pending.

## Staged coupled contact and joint convergence

The final-pose contact pass is followed by up to the existing 16 hard-joint iterations when a world contains joints and solid contacts. Each iteration projects hard-joint rows and then unilateral contact-normal velocities using the existing linear or oriented/compound angular impulse policy. The candidate does not integrate springs again, reapply restitution or position correction, or emit duplicate events. Swept-only pairs are not final contact constraints. Numeric failure rejects the candidate before scene synchronization. Worlds without joints retain their existing solver path. This is bounded velocity coupling, not an accumulated-impulse manifold solver or a proof of general stacked/rolling convergence. Impact-time hard-joint propagation is staged through the same velocity coupling; broader multi-pair impact convergence remains open. Regression source covers a filtered two-body distance joint transmitting a ground impact in discrete and continuous modes, followed by sustained support. Native execution and performance acceptance remain pending.

## Staged angular heightfield sweeps

For each moving oriented vertex or compound sphere center, its interval displacement encloses a horizontal rectangle of possible probe coordinates and a minimum vertical support height. The maximum of a bilinear cell on a clipped rectangle is at one of its four corners. A clear comparison therefore certifies the full interval; potential contacts refine in the existing left-first angular search and share its depth, interval and surface budgets. Zero-padding observations delegate to the existing terrain cast. Sphere support remains the declared center/radius probe; oriented boxes use their eight vertices. Near-contact witnesses may be conservative on steep slopes or at finite field edges. Initial tangent or separating blocking contacts are still refused rather than skipped. Regression sources exercise analytic flat-field crossings by a rotating rod and offset spheres, simultaneous upward translation, trigger filtering and event lifecycle, and linked-scene rollback at unresolved tangent contact. Native execution and broader rolling/terrain response remain pending.

## Staged translating-platform traversal

When eligible matching kinematic geometry is present, the normal fixed tick first moves the actual world through CCD. The step correction consumes only untraveled forward drive, projected from the actual displacement; it does not undo ordinary lateral sliding or advance the kinematic world a second time. It tests current support, direct obstruction, ceiling, forward clearance and landing with frozen final obstacle poses. Ground snap similarly uses the actual final support geometry and inherits its vertical translation speed; a descending support can separate from a stationary grounded character without disabling snap. The prepared jump request still excludes traversal. Accepted corrective paths observe triggers at the final poses, without treating their query displacement as one second of platform movement. Dynamic or rotating matching bodies and incident joints retain ordinary CCD. This is a bounded endpoint correction after time-resolved world motion, not a fully time-parameterized multibody step trajectory. A separate certified flat yaw-platform inheritance path is described below. Regression sources extend the static curb and ceiling cases with moving curb/trigger and moving ceiling variants, and test snap from a static ledge onto a descending platform followed by a jump. Native execution pending.

## Staged oriented face contact patches

Direct oriented-box/plane contacts use the actual supporting vertices. Box face/face contacts clip the incident quadrilateral against the four reference face boundaries and retain up to eight unique points; edge-only, compound and other unsupported patch cases retain the representative witness solver. Each patch captures pre-response restitution targets, then uses sixteen projected sequential iterations with per-point accumulated unilateral normal impulses and two-dimensional tangent impulses bounded by static/dynamic Coulomb friction disks. Penetration correction is applied once per pair. The same resolver participates in the discrete and CCD paths. Contact queries and event identity remain one representative witness per body pair. The solver uses fixed local storage, not a persistent contact cache. Native tests, cross-pair accumulated manifolds, persistent warm starting, compound/mesh patch generation and general rotating resting contacts remain open. Regression sources cover a broad flat box contacting a plane and a rotated incident box face contacting another box, with zero and nonzero friction, angular response and single pair events.

## Staged compound support manifolds

The compound response collects actual child-pair witnesses at the current candidate pose and builds the supported face patches from those child geometries. Contacts aligned with the selected pair normal are reduced to at most eight distinct points by deterministic tangent-direction extrema. The parent owns the impulse response and inertia; a gap between children is not filled with an artificial collision surface. Repeated child/surface visits are charged to the same shared collision budget, and exhaustion propagates as a transactional limit failure. A single witness remains the fallback for unmatched or isolated contacts. Multi-normal groups, full mesh face clipping, persistent caches and cross-pair convergence remain open. Regression sources cover separated sphere or box feet contacting a plane or an oriented box, symmetric torque, grounding and unique pair events. Native execution pending.

## Explicit pivot-centered kinematic clearance

`henka_physics_body_try_rotate_about_point` certifies a circular center trajectory around a world-space pivot together with the oriented box's actual angular trajectory. It is not a linearly interpolated center chord. The existing angular interval search bounds orbital center travel by the arc length from its midpoint in addition to the shape's rotation envelope. A whole-orbit broadphase for a frozen box evaluates all eight moving OBB corners using their analytic sinusoidal world-axis extrema, with outward numerical padding; only a strict separating axis skips the otherwise unchanged exact interval traversal. The input must be a stationary, solid kinematic oriented box with zero collider offset and no attached joint. All reciprocal-filtered solid obstacles share the existing traversal budgets and are frozen at their authoritative current poses; this explicit operation does not generate swept trigger events. A clear result publishes the transform through the existing body/linked-scene transaction, while a blocked result reports the earliest conservative witness and leaves both unchanged. Unsupported or unresolvable geometry, exhausted budgets, invalid input and failed publication are explicit errors with no pose or output mutation. This primitive does not implement a motor, game door behavior, persisted hinge, or simultaneous motion against a moving obstacle. Native regression fixtures distinguish a true arc-only obstacle from a chord-only obstacle, verify capsule obstruction and filter semantics, and exercise scene revision exhaustion.

### Authored hinged-door gameplay motion

HSCN v33 adds an explicit root-object hinged door descriptor, requiring an enabled interaction and centered solid kinematic OBB. The local hinge point follows authored scale and orientation; the local signed axis-angle specifies the one-way opening and the positive duration uses Play's fixed ticks. Ordinary F interaction first performs a read-only full-arc clearance certificate; each actual subsequent fixed tick rechecks current solids using the same orbital path. A newly arrived obstruction stops motion at the last certified pose. Reinteraction can retry; the existing authored interaction callback is dispatched only once after the endpoint. Stop restores the authored closed pose. Script position mutation, conflicting collider overrides/joints and separate physics bodies under the moving leaf are rejected rather than silently competing for its transform. With the optional manifest-bound ProjectState Boolean described below, checkpoint rehydration restores the physical open pose before script callbacks. This is not a general constraint motor, editor door authoring UI or generic script transform authority.

### Native door state in project progress

A project with the existing `project_state_enabled=true` may declare `runtime_scene.<scene>.door_state.<document-id>=<project-entity>:<project-behavior>:<key>`. The document ID must identify an opted-in v33 hinged door in that exact scene. The typed Boolean is native-owned: one door per project identity/key, no competing native clock/automatic-once authority, and script grants may only read the exact Boolean. The existing typed HUD may display it. A missing or false value means the authored closed pose; missing is only reserved as false after an initially clear interaction request, so capacity exhaustion cannot publish motion. TRUE is written by replacing the existing slot after the final certified tick, before dispatching the ordinary once-only endpoint callback. It records physical open state, not chapter completion, a separate award, or rendering quality. Existing HCP3 progress owns persistence; no second save file or scene rewrite is used. On fresh Play startup, after all authored bodies are materialized but before behavior callbacks, TRUE is rehydrated using the actual full-orbit clearance certificate. Wrong type, obstruction or unsupported geometry fails closed; no callback is replayed and previous checkpoint bytes remain unchanged. An incomplete interrupted opening restores the authored closed geometry from the false receipt.

## Transactional kinematic drive and separating angular contact

`henka_physics_world_step_fixed_kinematic_drives` stages one unique finite world-space linear/angular velocity command per selected live kinematic body inside the ordinary fixed-step candidate. Unlisted bodies retain their commands. The same scene transform publication commits the complete batch and simulation together; invalid inputs, allocation failure, unresolvable collision and scene publication failure retain prior velocities, transforms, observations and warm history. Only commanded bodies' prior warm pairs are filtered, using candidate-owned scratch. This allows synchronized mechanical assemblies to issue joint drive requests without partial commands on a failed tick. It is not a constraint motor, arbitrary force limit or independent simulation.

The angular blocking traversal accepts a separating witness only after the same pair has already been observed in the current candidate, and only for a centered kinematic OBB against a centered dynamic sphere when its fixed-axis projected gap and relative outward speed certify the entire remaining linear-center segment. The OBB's maximum point speed from rotation is bounded by its angular speed times circumscribed radius; float pose error is included. Initial/unobserved, deep, unsupported and uncertifiable grazing cases still fail closed. Every intervening impact recomputes the certificate; no prior proof survives a velocity change. Native regression coverage exercises floor/isolated motion in both body orders, collision enter/exit, rail rebound and recontact, refusal rollback, and linked-scene drive publication. This does not claim general angular contact resolution for arbitrary compounds or constraints.

## Staged invariant angular support and flat rotating platforms

A rotation axis exactly parallel to a static plane normal preserves the shape's normal support distance, so a linear gap test certifies this special case without repeatedly treating non-inward tangent contact as an unresolved angular impact. Upright oriented kinematic boxes rotating only about world Y also admit a finite top-support certificate for sphere and capsule pairs: the entire relative horizontal segment, including its radius and a numerical margin, must remain within the box's inscribed disk. Outside that certificate the general angular path remains authoritative. Observation queries retain initial touches; the blocking path can omit certified non-inward motion. Grounded capsule motion on such a platform inherits the finite yaw chord plus linear support velocity, with instantaneous tangential inheritance on jump preparation. The shared world remains the only pose publisher. Arbitrary tilting platforms, rotating edge traversal, general angular resting/rolling and native acceptance remain open. Regression sources exercise sustained plane spin and a translating quarter-turn platform with analytic capsule position.

## Staged global final-pose contact convergence

Worlds containing an explicit oriented box or compound shape collect final contacts before response. Reusable world-owned scratch storage grows with actual contact pairs, independent manifold groups, and simultaneous impacts. Each manifold retains representative contact rows. Scratch ownership remains separate from candidate simulation state and committed warm-start history. Allocation failure rejects the candidate transaction without publishing partial state. The solver prepares restitution targets before iteration, alternates traversal, and interleaves hard joints. Primitive-only worlds retain their established final-pose solver path. Additional warm-start, manifold and impact behavior is described below. Regression sources cover previous capacity boundaries, allocation failure rollback, workspace reuse and larger simultaneous-impact batches. Integrated native acceptance remains pending.

## Staged transactional contact warm starting

Discrete advanced-world final-pose rows can initialize from the previous committed fixed tick. The cache groups actual contact impulses by ordered body IDs, matches both local anchors within 0.01 units and the normal within a dot product above 0.999, and uses each previous point at most once. Slow contacts only qualify; impulses are damped to 85 percent and projected onto the current unilateral normal and static friction disk. Strong impacts and separated features do not qualify. The shared solver can release initial impulses with signed increments. Cache storage grows with qualifying contact groups, retaining representative points within each group. Candidate storage is separately owned; cache and diagnostics publish only with successful world/scene synchronization. Body destruction, external pose/collider/type/material/velocity changes, direct impulses and topology changes invalidate affected history; reset, gravity/timestep and CCD mode changes clear it. The previous cache expires when a successful tick has no qualifying contacts. Final CCD rows do not replay impact impulses; initial-support CCD caching is described below. Public solver diagnostics report committed pair/row/warm-start counts and iterations; failed candidates preserve previous statistics. Regression sources cover reuse, material invalidation, reset and failed-tick diagnostics. Native and performance acceptance pending.

## Staged independent compound contact normal groups

The final-pose solver now collects all actual compound child-pair witnesses under the shared surface budget. Witnesses with compatible normals retain deterministic actual tangent extrema; perpendicular or materially different normals create independent groups. Each group retains up to eight representative points; group and pair storage expand according to actual allocation availability. All groups participate in the shared accumulated contact and hard-joint iterations. Allocation failure refuses the candidate instead of blending or dropping normals. Grounded body flags consider each actual normal. Public pair contact and event identity remain singular; the controller still consumes the representative public witness. Cache lookup selects an unused previous group with the closest compatible normal, then applies the existing one-use local-anchor matching. Diagnostics distinguish solid body pairs, manifold groups and total rows. Full mesh face manifolds, simultaneous impact groups and general angular resting/rolling remain open. Regression sources exercise two separated sphere children striking perpendicular faces of one box in both creation orders, separate constraints, grounding and unique pair events. Native execution and performance acceptance pending.

## Staged static triangle mesh face manifolds

Advanced final-pose contacts against a static triangle mesh use actual transformed indexed triangles under the existing shared visit budget. An oriented-box or compound box child first uses the existing SAT contact authority in box-local coordinates. Face-aligned SAT contacts clip the triangle against the six box slabs, with at most nine polygon vertices and the existing 0.00001-unit contact skin. Each retained point belongs to the triangle; aligned points from adjacent triangles reduce to actual tangent extrema. Edge-axis contacts retain their closest-feature witness. Sphere children use the existing round/triangle distance witness. Separate actual normals enter independent groups and use the parent inertia, accumulated impulses and committed cache. No geometry is created across gaps between triangles. Representative row reduction and shared surface-visit budgets still apply; this is final-pose static-mesh contact generation, not continuous multi-triangle impact resolution, mesh/mesh dynamics or adjacency-aware seam/edge smoothing. Regression sources cover a rotated box on a triangulated floor, one mesh with perpendicular floor and wall contacts in either body order, and a box moving through an actual gap. Native and performance acceptance pending.

## Staged simultaneous time-of-impact contact batches

The CCD loop retains every blocking body pair with exactly the earliest represented impact time using expandable workspace. It advances the world once to that time, observes canonical pair events, and prepares accumulated contact rows for all those pairs before changing velocities. Advanced shape pairs and triangle meshes use their actual contact groups and clipped patches at the impact pose, preserving a conservative angular witness when the exact group query does not reproduce it. The solver interleaves hard joints and contact impulses, captures restitution targets once for the batch and preserves the shared surface-visit budget. One isolated non-mesh primitive pair retains the legacy response path. Impact contacts do not directly mark final grounding; final-pose contact collection remains authoritative. Separate impact batch, pair and row counts are available through the committed solver diagnostics. Near but unequal times are not treated as simultaneous. Repeated zero-time events, persistent CCD impulse reuse, and general angular grazing still require further work. Regression sources cover an exact-time two-plane impact with unaffected tangent movement and a swept box contacting two coplanar triangles. Native execution pending.

## Staged continuous initial-support warm starting

CCD now reuses the previous committed contact impulse estimate at most once, during the first zero-time manifold impact batch. Only slow, non-bouncing rows with matching body-local anchors and normals qualify; cached guesses remain damped, friction-bounded and releasable by signed accumulated impulse increments. A later impact clears the candidate's seed cache because the load or support geometry may have changed. The final-pose CCD solve does not replay initial impulses or overwrite the initial-support cache. Isolated legacy primitive non-mesh impacts keep their original response. Existing reset, body mutation, configuration and joint topology invalidation remains authoritative. Committed diagnostics separate impact warm-started rows from the total. This is bounded initial-support caching, not unrestricted persistence across different impact times, sliding features or collision islands. Regression source covers repeated initial sphere/OBB support, unchanged position and velocity, single reuse, mutation invalidation and reset. Native and performance acceptance pending.

## Staged indexed coplanar sphere seam handling

Final-pose advanced mesh manifold collection can suppress a redundant sphere-child contact at the interior of a shared indexed edge. Suppression requires exactly one adjacent triangle, opposite sides of the edge, a coplanar surface, and an actual face-aligned sphere witness strictly inside the adjacent triangle. The remaining face witness is generated normally, not fabricated or blended. The adjacency scan charges every inspected triangle to the existing surface visit budget. Nonmanifold edges, vertices, unmatched indices, open edges, folds and unsupported cases retain their original contacts. Impact-time and public cast witnesses remain unchanged, and capsule/box adjacency handling is not included. Regression sources contrast two sphere children straddling a coplanar indexed diagonal with the genuine exposed edge after removing a triangle. Native and performance acceptance pending.

## Grounded transport and character stride

On a continuous kinematic contact the controller inherits horizontal
translation and the supported upright box yaw chord. Movement tuning uses
the previous solved velocity relative to that transport. Horizontal
damping acts on relative motion. A jump retains the existing instantaneous
departure calculation. Static contacts keep their original response.

Call henka_character_controller_get_planar_carry after the usual single
prepare, fixed step and sync sequence. This reads the synchronized XZ
transport without advancing anything. Translation uses the difference
between support positions. Rotation uses the same fixed step chord as
the velocity command. Keep the support command and timestep stable between
prepare and the physics step. A changed contact, cleared transform or
unprepared sync has no carry sample.

Play subtracts this displacement from solved travel for stride phase and
heading. It still reports world velocity for camera and gameplay consumers.
This does not plant individual feet or apply platform yaw to the view.
