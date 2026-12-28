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

### Explicit automatic dialogue after a Boolean threshold

A runtime scene can optionally declare one automatic-only dialogue. Omission
preserves the ordinary interaction and route behavior. The example below
uses generic authored identities; the owner is a distinct non-interactable
object with an enabled Lua behavior, not the player or an exit. The graph
must be an existing valid confined HDLG file. It is not also declared as
an ordinary `dialogue.<id>` binding.

```ini
runtime_scene.main.automatic_dialogue.owner=4
runtime_scene.main.automatic_dialogue.behavior=6
runtime_scene.main.automatic_dialogue.graph=automatic.hdlg
runtime_scene.main.automatic_dialogue.threshold=2
runtime_scene.main.automatic_dialogue.condition.1=true
runtime_scene.main.automatic_dialogue.condition.2=true
runtime_scene.main.automatic_dialogue.once_key=3
runtime_scene.main.project_state.4.6.1=900:901:1:bool:r
runtime_scene.main.project_state.4.6.2=900:901:2:bool:r
runtime_scene.main.project_state.4.6.3=900:901:3:bool:r
runtime_scene.main.automatic_dialogue.dispatch_started=true
```

The condition suffixes and once key are explicit requester-local grant keys
on the exact owner behavior. Conditions must refer to distinct project
Boolean identities; missing values count as false, wrong types fail closed.
Threshold must be positive and at most the number of distinct conditions.
The once grant is read-only to the script and its canonical project identity
cannot be granted by another requester or aliased by another grant anywhere
in the runtime scene catalog. It cannot be displayed in the project State HUD.
The host alone can claim it as true. A condition can independently be an
explicitly authored HUD field; the trigger creates no display fields.

The standalone player evaluates this only after successful simulation advance
in Running without a competing interaction, modal, or route input capture.
The opening frame does not dispatch the first choice; subsequent frames use
the same native modal input ownership as ordinary dialogue. Ordinary F does
not open an automatic-only graph. The native START and the claim are admitted
by the existing local/project State transaction. Default START is claim-only.
When `dispatch_started=true` is authored, the existing typed OnDialogue
callback is also invoked for START within that transaction. A failed callback,
forbidden API, type mismatch or allocation failure publishes neither State
candidate and no once claim. A claimed failure faults Play rather than
replaying a partially executed callback; the standalone player does not save
failed playback. A successful claim remains true after cancel, end, scene
handoff and a restored explicit HCP3 checkpoint. This is not wall-clock
scheduling, automatic persistence or editor Preview support.

### State-conditioned native choices

An explicitly opted-in Project State scene can attach conditions to an
existing ordinary or automatic-only HDLG choice. The namespace uses the
exact target object, node ID and choice ID; the graph ID and enabled Lua
requester behavior identify the authored binding and grants. All values
below are generic authored examples.

```ini
runtime_scene.main.choice.3.1.7.graph_id=42
runtime_scene.main.choice.3.1.7.behavior=5
runtime_scene.main.choice.3.1.7.bool.1=true
runtime_scene.main.choice.3.1.7.bool.2=false
runtime_scene.main.choice.3.1.7.threshold=1
runtime_scene.main.choice.3.1.7.i32.9.ge=2
runtime_scene.main.choice.3.1.7.sum.3=500
runtime_scene.main.choice.3.1.7.sum.4=750
runtime_scene.main.choice.3.1.7.sum_compare=le
runtime_scene.main.choice.3.1.7.sum_budget_key=10
```

The rule's Boolean, integer and sum groups are conjunctive. Boolean rules
count distinct matched expected values (missing Boolean values count as
false); omission of threshold requires every listed condition. An explicit
threshold is positive and cannot exceed the number of Boolean terms. Exact
signed i32 comparisons use `eq`, `ne`, `lt`, `le`, `gt`, or `ge`;
a missing integer does not satisfy any comparison. The optional sum uses
distinct Boolean-selected nonnegative i32 costs, with checked signed 64-bit
addition; there is no separately stored total, inferred permission or
arbitrary expression evaluator. It compares against exactly one signed i32
fixed `sum_budget` or an explicitly granted `sum_budget_key`. A missing
typed budget cannot admit a choice. Duplicate or aliased terms within a
group, wrong types, unknown requester/graph/node/choice, empty conditions,
incompletely authored sum and overflow fail closed. The internal automatic
dialogue once key cannot be a condition or budget.

Choices without a rule retain their existing ordered behavior. A rule reads
the same live, authoritative Project State store through the exact typed
grant reader used by automatic-dialogue admission. The standalone player
installs a native read-only predicate on each affected runtime graph before
Start. Both UI projection and the core Choose transition query it; the
latter rechecks the current graph, node, choice and revision before changing
the cursor, including if a caller bypasses the widget. The actual interaction
and transactional Lua callback remain independently authoritative.

Unavailable choices are omitted from the measured page and keyboard focus
list; no condition names, values, costs, or budget are rendered implicitly.
The exact ordered available set (not merely its size) invalidates the old
page/focus/pointer capture and consumes no stale Enter or click release.
No eligible choices leaves dialogue active with Cancel/Escape. Predicate
errors similarly deny every choice, permit cancellation, and report the
error without committing a transition. This is configured standalone
runtime behavior, not a separate dialogue editor, hidden campaign store or
a generic arbitrary script execution feature.

### Optional selected-items summary inside a dialogue

A scene may explicitly display the sum already owned by one conditioned
choice rule on the active graph node. The summary references the exact
`target.node.choice` of that rule, even if the referenced choice itself is
currently unavailable. A node can have at most one summary. For the preceding
example with sum terms 3 and 4:

```ini
runtime_scene.main.summary.3.1.7.title=Selection
runtime_scene.main.summary.3.1.7.format=cents
runtime_scene.main.summary.3.1.7.prefix=$
runtime_scene.main.summary.3.1.7.total_label=Total
runtime_scene.main.summary.3.1.7.budget_label=Available
runtime_scene.main.summary.3.1.7.term.3=First item
runtime_scene.main.summary.3.1.7.term.4=Second item
```

Every referenced sum term requires exactly one nonblank, distinct,
player-facing label using its existing requester-local Boolean grant key.
The summary contains no new costs, conditions, grants or budget; the already
validated sum rule is the sole authority. It uses the same checked integer
sum evaluator as the choice gate. Only true selections have item labels
shown, in the rule's authored order. Absent Boolean selection fields mean
unselected, consistently with the choice rule. The total is the computed
sum; the available value is the exact same fixed or typed rule budget.
`format=integer` renders signed integers, while `format=cents` converts
integer cents to signed fixed two-decimal display without floating point.
The optional display prefix is authored text, not a currency conversion.

The host submits only an ephemeral presentation view to the existing
measured, paged dialogue. Exact selected identities, totals, available values
and validity changes update the view revision; stale pointer release or
Enter cannot activate the reflowed controls. A missing typed budget, wrong
type, overflow or display allocation failure shows no item/total/budget
values, explicitly presents an unavailable summary and suppresses dialogue
choice controls until recovered. Body/page navigation and Cancel/Escape
remain owned by the modal. No hidden State fields are rendered, no local or
project State is mutated, and a summary is not a replacement for the
independent core choice authorization or transactional gameplay scripts.

### Exact active-scene residence and ordered timed events

Standalone runtime scenes can opt into an exact host-only residence clock
and named automatic events. The clock identity is an explicitly reserved
project State identity/key, not a script grant or a displayed value. All
declared clock identities must be unique and cannot alias any authored
project grant. The clock is accumulated native monotonic nanoseconds, not
render frames, simulated tick count, calendar time or time since program
launch.

```ini
runtime_scene.main.clock.identity=800:801:1
runtime_scene.main.automatic_event.notice.owner=4
runtime_scene.main.automatic_event.notice.behavior=6
runtime_scene.main.automatic_event.notice.graph=automatic.hdlg
runtime_scene.main.automatic_event.notice.order=10
runtime_scene.main.automatic_event.notice.after_ms=300
runtime_scene.main.automatic_event.notice.once_key=3
runtime_scene.main.project_state.4.6.3=900:901:3:bool:r
```

Each named event uses its own exact non-interactable authored object and
enabled Lua requester identity, a valid HDLG graph, a unique positive
`order`, and an exclusive read-only Boolean once grant. The distinct owner
requirement preserves the existing unique graph-binding and conditioned
choice identity contract; it is not a count limit. It can specify a
positive exact `after_ms` (which must be representable in nanoseconds),
a positive Boolean threshold and distinct `condition.<key>=true` fields,
or both. A timer-only event does not need synthetic condition fields.
A named threshold-only event does not need a clock. An explicit
`dispatch_started=true` retains the existing atomic START callback
semantics. Legacy `automatic_dialogue.*` remains unchanged and is
evaluated before named events if both are authored. Named events are
evaluated in their unique ascending order, never by manifest entry order.
At most one becomes active on an otherwise unowned successful Running
frame; others are evaluated again after modal close, route input release
or the next eligible frame. No stale eligibility is queued to bypass
the current typed predicate.

Time is sampled from the same native monotonic source as the engine
frame clock (QPC on Windows, POSIX monotonic where supported), using
checked exact integer counter conversion. There is no UTC/calendar
fallback for this clock. Rendering stalls and the bounded fixed-tick
simulation debt do not slow or accelerate accumulated residence. The
clock runs at one real second per accumulated second during active
Running, including dialogue. A timed event is first presented on a
successful eligible frame; a render stall cannot display a modal while
no frame is available. Refused counter sampling/regression, malformed
clock values or integer overflow fail closed without an automatic claim.

The first anchor is established after successful startup, excluding
initialization. On a valid route, the source accrues until the exact
pre-retirement boundary; its reserved value is copied into the staged
project snapshot before retirement, and the destination anchors only
after its scene is committed. Rejected route candidates leave the source
clock owner intact; the next active source frame includes its real time
once. Source time does not accumulate while another scene is active.
Manual editor Step, paused/stopped time, and standalone rendered
`--check-project` do not accrue residence or run timed events. Standalone
dialogue is not a pause of the game clock.

Residence and once state use the existing explicitly saved HCP3 project
scope. A nested HKS1 v2 payload is used only when a host-time record is
present (ordinary HKS1 v1 and nonclock HCP3 output remain byte exact).
Restoring a supported saved slot resumes that scene's accumulated residence;
off-process time is not added. Unknown or wrong-type reserved clock
records reject restoration, never silently remap to another scene. An
explicitly admitted timed START rechecks this exact reserved time inside
the existing dual-State transaction before the once claim. Failed
allocation/callback/route retirement never publishes an extra claim or
an implicit progress save.
