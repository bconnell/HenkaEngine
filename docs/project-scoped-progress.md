# Explicit project-scoped typed State progress

Scene-local State is deliberately isolated across scenes. A game can require
persistent items, objectives or campaign settings that have a project-wide
meaning. The same authoritative typed HKS1 State codec can represent such
values without treating a scene path or its local object IDs as global.

This foundation adds one explicitly admitted project domain to the existing
[scene progress collection](script-state-multi-scene-progress.md). It does
not add a parallel file or change HKS1. Project-wide identities are assigned
by the project host in a separate domain; the same entity ID, behavior ID
and numeric key may exist in a scene without aliasing project State. A
game host must independently authorize any script operation in the project
domain. These storage functions do not grant Lua or HenkaScript permission
to read or mutate arbitrary project State.

- The caller explicitly calls `henka_script_progress_enable_project_state`.
  Old callers refuse HCP3.
- `put_project_state` prepares and owns a cloned State store; a failed
  allocation retains the old value.
- `clone_project_state` returns an independent copy. There is no writable
  borrowed project State pointer.
- `replace_existing_project_state` copies completed validated State without
  allocation into an existing project snapshot. No scope is implicitly
  created or retired.
- An opted-in but absent project domain still saves exact HCP2 bytes. An
  explicitly supplied empty domain is present and protected from silent
  discard.

## Atomic envelope

HCP3 retains the HCP2 32-byte little-endian header layout, with distinct
magic HCP3 (0x33504348), version 3, and the original project-ID length,
active scene path length, scene count, body byte length and CRC-32.

Body: project-ID bytes; active scene path bytes; u32 project HKS1 payload
length and its canonical HKS1 bytes; then the identical ordered HCP2 scene
records. The global payload is independently length-bounded by the existing
HKS1 store contract. It is not a scene record, does not count against the
admitted scene count and cannot be interpreted as a scene path. The writer
uses the same canonical State ordering for both scopes and streams one
payload at a time. No whole-file preallocation from untrusted counts.

HCP1 remains untouched. Existing exact HCP2 files and bytes are preserved
when project scope has no snapshot. An explicitly opted-in caller may
restore HCP2 without synthesizing global data and later commit an authored
project snapshot, resulting in HCP3. This never invents a relationship
between a scene-local value and a global value. A caller without opt-in
fails closed when opening or replacing HCP3. Save refuses to silently
drop any previously persisted scene or present project domain.

Malformed version, lengths, canonical record order, checksum or trailing
data fail before swapping the live collection. Atomic replacement/no-clobber
and exclusive cooperative owner requirements are the same existing slot
contract; CRC is an accidental-corruption check, not authentication.

## Standalone routed project integration

Project State is disabled unless the authored `henka.project` declares
`project_state_enabled=true` and at least one explicit scene-scoped grant.
A project with exactly one declared runtime scene (the canonical startup)
may opt in with no runtime routes; it uses the same HCP3 slot and scene
validation. A legacy non-opted-in route catalog or a multi-scene catalog
still requires explicit reachable routes. No synthetic exit is needed.
For example, in a synthetic project with existing scene tokens `shop` and
`home`, both having an enabled Lua behavior 6 on document object 4:

```ini
project_state_enabled=true
runtime_scene.shop.project_state.4.6.5=900:901:17:i32:rw
runtime_scene.home.project_state.4.6.7=900:901:17:i32:r
```

A grant maps only that exact scene-local object, behavior and script key
(`4.6.5` at the shop) to an explicitly authored project-domain identity
and key (`900:901:17`). IDs are canonical, nonzero decimal integers; keys
fit uint32 and identities fit uint64. Values are `i32` or `bool`; access
is `r` (read only) or `rw`. The same project key can deliberately be
shared by differently numbered local grants in another scene, without
sharing scene-local State. Missing, malformed, conflicting type, aliased
or unbound grants are rejected. The grant owner must be an enabled authored
Lua behavior in the corresponding scene document; the runtime validates
it again when preparing that scene.

Lua uses `ProjectState.GetI32(key)`, `ProjectState.GetBool(key)` (each
returns value and presence) and `ProjectState.SetI32(key,value)`,
`ProjectState.SetBool(key,value)` (success result 0). The host independently
checks identity, key, declared type and direction. Scripts never provide
arbitrary project identity; an ordinary execution identity does not itself
admit project State. Missing, wrong-type and unauthorized grants fail closed.
HenkaScript has no new ProjectState grammar in this increment.

Reads are permitted only by a granted Lua callback; global writes are
restricted to authored interaction/dialogue callbacks under a State-only
transaction. OnCreate, OnStart, OnUpdate, OnStop and other lifecycle
callbacks cannot mutate project State, including when a Lua error is caught.
If an interaction target has a write grant, all its affected callbacks share
one success-only transaction for both the local and project State. Dialogue
uses its existing transactional event receipt and the same dual-store
candidate. Attempts to invoke other host APIs, even malformed calls wrapped
in `pcall`, poison the transaction; callback failure or allocation failure
preserves the original stores. VM-local Lua variables are not transactional.
Legacy interactions without project write grants retain their prior behavior.

The standalone player owns a single active project store. It clones it for
a destination candidate before OnStart, so a failed candidate cannot publish
anything. Source Stop cannot mutate project State; successful retirement
publishes the admitted candidate, not a merged copy of local scene values.
A persisted project value with a type conflicting with an authored grant is
rejected before starting Play. Old unknown project keys are retained but
inaccessible without a grant. Explicit Save & Exit commits the active
project snapshot and the existing per-scene snapshots to one HCP3 slot;
HCP2 without the authored opt-in retains its exact old behavior. An
authored opt-in can deliberately restore HCP2 and begin an empty project
domain; a later explicit Save & Exit writes HCP3, never importing values
from local State. Unopted-in projects refuse existing HCP3 slots. Check
mode, failed startup or callback, ordinary close and interrupted processes
do not save progress. Authored scene/project/script bytes remain untouched.

The existing route condition still reads scene-local State. A granted
interaction can explicitly update that scene-local predicate in the same
transaction as a project quantity; route conditions do not implicitly
reference the project domain.

These typed semantics support a game-defined quantity or objective flag;
there is no built-in item catalog, inventory UI, pricing authority,
shopping transaction or arbitrary campaign database. Existing HKS1 bounds
remain and may require separately validated capacity evolution for large
authored inventories. Full private game integration and visual UI acceptance
remain separate.

## Explicit read-only gameplay HUD

An opted-in scene may display selected existing typed project State keys
in the nonmodal gameplay overlay. For example, the grant above can be
shown in both shop and home by explicitly declaring a field in each:

```ini
runtime_scene.shop.hud.01-owned.identity=900:901:17
runtime_scene.shop.hud.01-owned.label=Owned
runtime_scene.shop.hud.01-owned.type=i32
runtime_scene.shop.hud.01-owned.missing=0
runtime_scene.home.hud.01-owned.identity=900:901:17
runtime_scene.home.hud.01-owned.label=Owned
runtime_scene.home.hud.01-owned.type=i32
runtime_scene.home.hud.01-owned.missing=0
```

An optional boolean HUD field can request `presentation=notice`. It uses the
same typed, explicitly granted authoritative state and labels; it appears
nonmodally when that value first changes from absent/false to true during
the active scene. It remains available for approximately 4.5 seconds of
presented time, not time hidden by a modal. A successfully rendered first
notice is reported on the next engine frame. Initial or restored true
values are quiet, and an already presented notice does not replay in that
active scene. For permanent achievements, author the existing state flag
as a monotonic completion value; do not create a second persistence key
for UI presentation. The optional mode does not accept i32 fields.



Boolean fields also require distinct single-line `true` and `false`
display text. Fields are ordered by their canonical tokens, and each
identity/key/type must match an authored project grant in the runtime
scene catalog. Labels and explicit missing values are nonempty,
single-line UTF-8; unrecognized, incomplete, duplicate-key or type-
conflicting declarations fail admission before Play. The display has
no script write permission and never enumerates other State fields.
A scene without declarations keeps the previous gameplay display.

The HUD reads the single live project State, including successful
interaction/choice updates and restored progress. Missing values use
only the authored display text, not a newly created State value. The
HUD and interaction prompt share one scaled native UI frame, and
dialogue modal capture hides both. The overlay uses measured text,
flows rows into columns if needed, and rolls back its own presentation
when the entire display cannot fit or State reading fails. A diagnostic
describes the presentation failure; a valid interaction prompt and
gameplay remain available. Values are not silently clipped. No new
inventory persistence, item ownership or campaign system is introduced.

### Reserved host residence record

The optional standalone runtime scene residence clock reserves an explicit
exclusive project State identity/key. The native host stores its exact
unsigned 64-bit monotonic-nanosecond total using one host-time value. Only
the HCP3 project payload accepts this type: HKS1 magic with conditional
version 2, the original 40-byte record layout, low and high 32-bit payload
words and zero remaining payload/reserved words. HKS1 version 1 remains
canonical when neither native host type exists. Local editor files, HCP1 and
all scene-local checkpoint payloads reject host-time values; this is not
a new script type or grant. Old readers reject nested version 2 rather
than silently misreading it. A standalone owner additionally validates
that every restored host-time identity exactly matches a declared
exclusive scene clock before admitting playback.

### Native finite physical scalar record

The native State API can also hold an exact finite IEEE binary64 scalar
under an explicit identity and key. This is a codec and storage primitive,
not a gameplay controller. For example, a future thermal controller can
carry a temperature between scenes without quantizing it to float32 or
misusing the monotonic residence type. Values may decrease as well as
increase. The scalar stores the low and high 32-bit representation words
within the existing 40-byte record without altering the public value
union's alignment. NaN and infinity are rejected. Signed zero is preserved.

Only the opted-in HCP3 project payload admits the scalar: nested HKS1
version 3 is canonical when at least one native float64 record exists;
host-time records may coexist. HKS1 version 2 remains canonical for
host-time-only state; version 1 remains canonical for ordinary values.
Older readers reject version 3. Ordinary State files, checkpoints,
scene-local snapshots, and script grants cannot expose native scalars.
An existing native key cannot change to another value type by ordinary
set. The standalone player refuses restored native float64 records that do
not match a declared owning native physical-state identity. The codec
does not grant script access or itself define a temperature model.
