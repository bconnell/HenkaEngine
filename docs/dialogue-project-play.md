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
When bindings are present, F resolves before camera movement on that frame;
a bound target receives neutral gameplay input during the opening interaction.

The native dialogue widget displays the active node's speaker, body and ordered
choices in a dedicated UI context using the shipped verified Atkinson font
resource and engine scale transaction. The current page occupies its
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

The current UI presentation uses the product font repertoire and renderer
text/layout bounds, not the HDLG storage capacity. This foundation is not a
localization system or a claim that arbitrary Unicode glyphs/text lengths are
ready for visual gameplay. No private game dialogue or chapter is supplied.
