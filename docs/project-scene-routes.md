# Standalone authored scene routes

A standalone project can explicitly bind an authored interaction object to a
destination scene, with an exact typed State condition and authored player
spawn. A project with no runtime-scene or runtime-route namespace preserves
its existing single-scene Play and HCP1 restart behavior. This is not an
automatic scene traversal mechanism.

## Author a route

The example below uses illustrative local document IDs. Replace them with
the actual authored IDs and exact canonical paths from the project's scene
catalog. The existing startup player/dialogue fields remain the authority
for the startup scene; the route declaration does not duplicate them.

```text
schema_version=1
startup_scene=shop.hscene
player_mode=controller
player_controller_id=1
player_eye_height=0.6
dialogue.4=checkout.hdlg

runtime_scene.shop.path=shop.hscene
runtime_scene.home.path=home.hscene
runtime_scene.home.player_mode=controller
runtime_scene.home.player_controller_id=2
runtime_scene.home.player_eye_height=0.6

runtime_route.checkout.source=shop
runtime_route.checkout.destination=home
runtime_route.checkout.exit_id=5
runtime_route.checkout.condition_object=4
runtime_route.checkout.condition_behavior=6
runtime_route.checkout.condition_key=3
runtime_route.checkout.condition_i32=17
runtime_route.checkout.spawn_id=2
```

A non-startup scene may also have
`runtime_scene.home.dialogue.<document-id>=relative.hdlg`. Paths are exact
canonical catalog entries, not absolute paths, traversal, alternate case
aliases or duplicate physical files. A runtime scene token is a lowercase
ASCII identifier (letters, digits, underscore or hyphen); it scopes settings,
not State identity. Each scene must have an explicit existing root controller
and explicitly authored camera. Startup inherits legacy global settings; it
must not also duplicate scoped player or dialogue fields. All declared scenes
must be reachable by declared routes. Unknown, incomplete or conflicting
runtime keys, duplicate exit bindings and exit/dialogue overlap are rejected.

The exit must be an actual enabled authored interaction object, selected by
the normal F proximity/occlusion query from the bound player. The route's
condition names an enabled behavior on an exact source object, a nonzero
numeric State key, and exactly one of:

- `condition_i32=<canonical signed 32-bit integer>`
- `condition_bool=true` or `condition_bool=false`

The route checks the current committed **source scene-local** State value
after the ordinary successful OnInteract. Missing/mistyped or unequal State
denies the route; it is never interpreted as false/zero. An authored dialogue
can set the value through its existing committed OnDialogue State consequence.
There is no direct arbitrary script scene-load command or global State merge.
The destination spawn ID must be its declared player controller. The controller's
saved root transform is its spawn and the authored camera supplies orientation;
no automatic teleport marker, fallback pose or name heuristic is used.

A return route can be separately declared with its own source scene, exit,
condition and destination spawn. Every transition requires a new eligible
explicit F press. The same numeric local object or behavior IDs in different
scenes do not identify the same State.

## Transition transaction

The standalone player stages a fresh destination through the existing
engine-backed project scene loader, validates its scene-local binding and
outgoing route IDs, restores only its own previously retained State, loads
its own dialogue bindings, prepares separate audio resources and starts
isolated Play. It checks the actual root-controller position against its
authored transform and uses the existing zero-displacement solid sweep to
reject an obstructed spawn. The candidate is not the active renderer scene,
does not replace the host's shared dialogue UI and never pumps physical audio
before source retirement. An unavailable required audio/collider or other
unsupported source fails closed.

If candidate load, bindings, script start or spawn validation fails, the
original source remains live at its post-OnInteract state. Legitimate
OnInteract effects are not undone. The source scene, camera, runtime script
State and renderer owner are retained, and another route requires another F
press. Candidate-owned resources are retired. After all candidate checks and
snapshot admission, the source is detached and stopped. Its final State is
copied into the pre-staged exact scene snapshot without allocation, the active
scene changes and the candidate becomes the renderer owner. Movement,
interaction and look input stay neutral through the transition and until held
inputs release; the first-person camera follows the destination controller.

A source Stop/Destroy failure after retirement is terminal: the old VM cannot
be reconstructed, the candidate is destroyed, an error is reported and no
checkpoint is written. This is not a claimed exact rollback of arbitrary VM
lifecycle effects. Route diagnostics report denial, candidate rejection,
successful commit or retirement failure. The standalone interaction hint exposes only the currently admitted
authored prompt and input binding; the transition does not display stale
source-scene prompts or add new objective or inventory UI.

## Save and resume

A routed project maintains an in-memory [HCP2 multi-scene checkpoint core](script-state-multi-scene-progress.md)
collection even when persistent progress is disabled. Ordinary Play still
does not write authored project data. To opt into per-user progress:

```text
HenkaSandbox3D --play-project <project-directory> --progress my-game chapter
```

Explicit Escape outside dialogue after a successful frame saves the active
scene and independent visited-scene typed State in one atomic HCP2 slot.
Transitions never automatically write the slot. On restart the active
canonical scene is loaded before OnStart, with its own State, and every
stored scene must still match the declared runtime table. A later return
loads that scene's retained typed values. A crash, OS close, failed callback
or failed retirement does not write. The same per-user location and
single-owner lock rules from [standalone progress](project-player-progress.md)
apply.

A prior same-project HCP1 startup slot is not silently upgraded.
If deliberately migrating that known slot, append `--migrate-hcp1` to the
command. This requires a routed project and the actual same canonical
startup scene; the previous HCP1 remains unchanged until an intentional
successful Save & Exit publishes HCP2. A non-routed project still uses HCP1.

## Scope and authoring

Scene-local State is persistent; physics pose, camera pose, active dialogue
cursor, and VM-local variables are not. Each visit starts at the authored
controller spawn. No private game content, hidden checkout rules, or
cross-scene campaign-write API is inferred. Runtime-scene/route settings are
explicit authored manifest metadata for standalone Play; editor route
authoring/rename/delete UI is not yet integrated. If an authored edit leaves
a referenced scene path or document identity dangling, runtime validation
fails closed rather than silently rewriting the project or guessing a target.
Actual trigger-volume-driven transitions and further campaign systems remain
separate work.
