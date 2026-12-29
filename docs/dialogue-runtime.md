# Native dialogue runtime foundation

`henka/dialogue.h` exposes a headless C17 dialogue state machine in the shared
`henka_runtime` library, usable by both native client and dedicated/headless
games. It does not require a particular game genre, UI, input device, voice
model, script backend or online service.

## Authored graph and ownership

The game supplies a `henka_dialogue_graph`: nonzero immutable graph ID, entry
node ID, and an array of nodes. Each node has a nonzero ID, speaker (empty
means narration), nonempty text and one or more authored choices. Each choice
has its own nonzero ID, nonempty label, and target node ID. A target of zero
is an explicit ending; a single authored "Continue" or "Close" choice is a
valid ordinary non-branching node. Node IDs and choice IDs are independently
unique across the graph. Choice display order is the authored order.

Creation validates Unicode UTF-8 scalar sequences, duplicate identities,
missing targets, entry identity, all nodes reachable from entry, and all
nodes having some path to an explicit end. Cycles with exits are valid;
unreachable nodes and inescapable subgraphs are not playable graphs. Storage is
dynamically sized with checked arithmetic and allocation failure; no fixed
node/choice limit. Creation requires an initialized empty output slot; an
existing live output is rejected and preserved. A failed creation frees its
partial allocations and publishes no new instance.

The runtime snapshots strings, nodes and choices by value. Callers may release
their source descriptors after creation. Views borrow immutable snapshot data
until instance destruction; they must not be cast to mutable memory or used
after destruction. The instance has a single caller-owned lifetime and is not
a synchronized concurrent data structure.

## Lifecycle and adapter contract

| Operation | Preconditions | Result |
|---|---|---|
| Create | Complete valid graph | Idle, revision 0 |
| Start | Idle / ended / cancelled | Entry node active, `STARTED` event |
| Choose | Active, current revision, choice ID belongs to current node | Next node active, `CHOICE` event; or ended, `ENDED` event |
| Cancel | Active, current revision | Cancelled, `CANCELLED` event |

All successful transitions advance the instance revision and return one value
event containing graph ID, new revision, source node, choice ID, and destination
node (zero for end/cancel). Starting/cancelling uses choice ID zero.
Invalid/stale requests return an error, leave state/revision unchanged and
clear the event rather than publishing a misleading previous event.
Repeated input from a previous view cannot choose or cancel a later view of
the same node, even after restarting the instance. Revisions are local to a
single instance; the adapter must retain the correct instance lifetime and
graph identity.

An adapter displays only the current active view's speaker, text and ordered
choice labels. It should retain that view's revision with any click/press and
submit the stable choice ID, not an array offset. Inactive views have no node.
The runtime does not perform game consequences, queue audio, send network
messages or read/write any files. An adapter may use returned events to update
the game's existing script/campaign state, drive an authored audio cue, or
select a later graph. Authoring data is supplied by the game; this API does not
introduce its own persistence state. The separate [authored dialogue asset](dialogue-asset-format.md) stores only immutable graph definitions, not runtime cursors.

The shared native UI widget in `henka/ui_dialogue.h` displays measured, paged
choices with keyboard and pointer input, explicit cancellation, and revision
checks. It returns runtime events rather than storing campaign consequences.
The game host must consult its capture predicate before dispatching underlying
gameplay and present it as an exclusive navigation scope, including when layout
fails.

The [standalone project dialogue bindings](dialogue-project-play.md) provide
authored interaction launch and game-host input routing. Editor asset authoring,
subtitle/audio integration, save/reopen of campaign consequences, and level
transitions remain separate integration gates. This
foundation is not a finished dialogue authoring editor or gameplay chapter.

## Validation

`henka_dialogue_tests` covers invalid graphs and UTF-8, stable choice identity,
authored order, deterministic start/choose/end/cancel/reentry, stale views,
unreachable and trapped nodes, ownership of copied data, and allocation fault
recovery. It also verifies transitions are allocation-free. The tests are
registered with CTest and run against the shared native runtime.

`henka_dialogue_ui_tests` covers measured layout, pagination, focus, stable
choice identification, stale input, cancellation and failure containment.

### Optional native choice authority

Before first Start, a trusted native host can bind one immutable choice
predicate using `henka_dialogue_set_choice_gate`. The context is borrowed
until graph destruction; its callback is read-only, and reentrant cursor
mutation is rejected. The graph's authored nodes, choices and ordering are
unchanged. The UI uses `henka_dialogue_choice_available_at` at the current
revision; `henka_dialogue_choose` independently rechecks the same gate before
publishing a transition. A false or failed gate leaves the cursor and event
unchanged. Legacy graphs with no installed gate keep their original behavior.
Cancel remains independent of all gates.

The optional `henka_ui_dialogue_draw_with_summary` view provides authored
read-only labels/values between the body and choices using the same shared
measured layout and page navigation. Its trusted native owner increments the
presentation revision when the exact ordered display changes. The widget
invalidates previous focus and pointer activation on a changed summary.
An unavailable view displays an explicit notice without values, omits
choices and retains modal cancellation; no runtime cursor or State is changed
by rendering a summary. Without a summary the original Draw entry point
retains its behavior.
