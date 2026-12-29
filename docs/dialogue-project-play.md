# Standalone project dialogue bindings

A standalone `HenkaSandbox3D --play-project <project directory>` may opt into
native conversation presentation using existing authored Scene Document
interaction targets and [HDLG assets](dialogue-asset-format.md). No project or
runtime state is written automatically.

In the existing `henka.project` manifest, add one key per authored interaction
target in the startup scene:

```ini
schema_version=1
startup_scene=main.hscene
dialogue.17=dialogue/shop.hdlg
dialogue.29=dialogue/phone.hdlg
```

### Bind an existing HDLG in the editor

Open the saved startup scene, select the intended object, and expand **Object
Details → Interaction**. Enable Interaction if necessary. The current Dialogue
binding is shown; enter a confined project-relative `.hdlg` path and choose
**Bind Dialogue** or **Rebind Dialogue**. **Remove Dialogue** clears the binding
without deleting the authored HDLG file. Bind and Remove are staged project
settings, not an automatic write: **Save** in the top scene-document action strip (not the native mesh
Save Project button) publishes the manifest with
the scene transaction. Discard restores the saved binding. A saved binding must
be removed and saved before disabling Interaction or deleting its target. A
startup switch or Save As cannot reinterpret the draft's scene-local identity;
save or discard the draft first. Conflicting external `dialogue.*` changes
require reopening the project rather than silently overwriting them.

The numeric suffix is the exact nonzero 64-bit Scene Document identity, not an
object name, runtime entity handle or array index. It has canonical decimal
spelling (no leading zeros or signs). Duplicate keys, including settings
whitespace-normalized duplicates, are rejected transactionally. Asset paths are
project-relative and confined by the native HDLG loader; targets must exist in
the startup scene and have an authored enabled interaction. The native graph
must load and validate before standalone Play begins. Startup scene switches
fail closed while dialogue bindings exist; removing/re-authoring the bindings
is necessary to intentionally bind another scene. Existing scene moves retain
identity through the scene move transaction.

F dispatches the existing native interaction once, including any current
`OnInteract` behavior. The actual available target's bound dialogue then opens;
unbound, occluded, disabled and out-of-range targets do not open dialogue.
A project with no bindings retains the existing standalone interaction path.
The standalone player and editor also show the authored interaction prompt
and currently configured interact binding only when the same native target
resolver admits the target. The hint is read-only and uses the existing
scaled UI/font; it disappears for unavailable/occluded targets and during
dialogue opening, closing and route handoffs. Visibility-only polling
can reject impossible candidates before expensive geometry reads; any
possible candidate still delegates to the full authoritative query.
An explicit press always retains the original detailed eligibility result.
When bindings are present, F resolves before camera movement on that frame;
a bound target receives neutral gameplay input during the opening interaction.

The native dialogue widget displays the active node's speaker, body and ordered
choices in a dedicated UI context using the shipped verified Atkinson font
resource and engine scale transaction. Standalone dialogue uses the existing
Dark theme on its dedicated game UI context, with the editor theme unchanged.
Other game hosts can choose Light or Dark using the existing
`henka_ui_set_theme` API. The current page occupies its
measured content height within the safe dialogue bounds, anchored at the lower
edge so short conversations leave more of the scene visible. Longer pages
retain the available viewport capacity. Arrow keys/Tab, Enter, and pointer
selection activate the native widget. Escape cancels instead of exiting while
a dialogue is active; outside dialogue it exits normally. Gameplay actions and
camera look/movement remain suppressed throughout all modal frames, including
opening/closing and render failure. World simulation, other controllers,
scripts, and audio continue with neutral player input. A presentation failure
(for example an oversized text item, small viewport, allocation failure, or
unsupported glyph/repertoire) does not truncate or silently choose; explicit
Escape cancellation remains available even when the widget cannot draw.

Each binding owns its native dialogue instance and retains its revision across
reentry. The host receives full graph/node/choice/target identity and exact
native event kind; owned automation can inspect the event diagnostics. The
existing interaction script is not replaced or invoked again for UI choices.
The opt-in [dialogue script consequence bridge](dialogue-script-bridge.md)
delivers exact choice, end and cancel events to target behaviors through the
existing typed State authority. Game-specific consequences, scene transitions,
voice/cutscene, and persistent dialogue cursor remain separate integration gates.

Editor Play shares the same native dialogue runtime and event authority.
With the Game Authoring controller active and Tools hidden, F opens the
selected bound target. The editor temporarily presents the existing Dark
game theme inside the live UI context; modal input cannot reach editor tools
or gameplay. Escape cancels the dialogue without exiting the editor;
Stop, scene replacement and shutdown dispose the preview instance and restore
editor presentation. Staged current-scene bindings can be previewed without
saving the project manifest; other scenes do not inherit same-numbered IDs.

The current UI presentation uses the product font repertoire and renderer
text/layout bounds, not the HDLG storage capacity. This foundation is not a
localization system or a claim that arbitrary Unicode glyphs/text lengths are
ready for visual gameplay. No private game dialogue or chapter is supplied.
