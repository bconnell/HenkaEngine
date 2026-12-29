# Editor Controls

> **Status:** Available bounded viewport-transform controls

The Sandbox provides local action-based transform controls for selected visible objects.

## Transform controls

| Action | Input |
| --- | --- |
| Move | `M` or `G` |
| Rotate | `R` |
| Scale | `S` |
| Constrain X | `X` |
| Constrain Y | `Y` |
| Constrain Z | `Z` |
| Apply | `Enter` or `Left Mouse` |
| Cancel and restore original transform | `Escape` or `Right Mouse` |
| Stepped adjustment | Hold either `Ctrl` |
| Fine adjustment | Hold either `Shift` |

Right Alt may be AltGr on international layouts. It is not a default editor shortcut or an alias for Left Alt/Ctrl. An explicit custom stepped/fine modifier may use Right Alt; avoid that binding if the key is used for text entry. Viewport orbit retains its Left Alt shortcut.

Move the mouse after starting a transform to preview the result.

Current defaults are:

- Move starts on the X axis until constrained.
- Rotate starts on the Y axis until constrained.
- Scale keeps the center square for uniform scaling and adds X, Y, and Z axis
  handles for changing only the corresponding local scale component. The axis
  handles follow the selected object's orientation.

## Numeric World Transform Inspector

Object Details provides numeric Position and Scale fields for registered scene
objects, plus Euler Rotation fields in degrees. Field edits remain pending until
**Apply** publishes the complete transform through Game Authoring and its
undo/redo history. **Revert** discards pending values and restores the current
authoritative transform. The inspector is unavailable while Play is active or
when the selected object is not registered and editable through Game Authoring.
See [Object Details in the UI guide](ui.md#object-details) and the
[Sandbox help](help/sandbox3d.md#object-details-panel).

## Local profiles

The active profile and bindings appear in the Sandbox Help utility. Profiles are stored in the local `sandbox3d.settings` key/value file.

### Built-in profiles

The protected built-in profiles are:

- `Henka Default`
- `Alternate Move`
- `Direct Transform`
- `Compact Tools`
- `Axis Focused`
- `Precision Layout`
- `Familiar Modeling`

Built-in profiles expose the transform actions currently supported by Henka. Custom profile creation and editing are configuration-based in the current UI foundation.

## Custom profile example

The following configuration creates `My Controls` from the `Henka Default` base and keeps the standard transform bindings:

```text
controls.version=1
controls.active_profile=profile-my-controls
controls.custom_count=1
controls.custom.0.id=profile-my-controls
controls.custom.0.name=My Controls
controls.custom.0.base=0
controls.custom.0.move_tool=M,G
controls.custom.0.rotate_tool=R
controls.custom.0.scale_tool=S
controls.custom.0.constrain_x=X
controls.custom.0.constrain_y=Y
controls.custom.0.constrain_z=Z
controls.custom.0.confirm_transform=Enter,Mouse Left
controls.custom.0.cancel_transform=Escape,Mouse Right
controls.custom.0.snap_modifier=Left Ctrl
controls.custom.0.fine_adjustment_modifier=Left Shift
```

## Validation and fallback behavior

Profile names are trimmed and must be unique and non-empty. Profile identifiers must also be unique and remain stable across profile renames.

The loader validates:

- format version;
- active-profile references;
- binding keys;
- duplicate bindings;
- supported input names;
- custom profile IDs and names.

Invalid control configuration activates `Henka Default`. The malformed entries remain untouched during ordinary shutdown so the file can be inspected and corrected.

`Reset Settings` restores the default profile.

### Explicit Parent Use

For a noninteractive decorative child in Object Details > Interaction, Bind Parent Use pins its current visible, interactive direct parent. The parent's name remains visible. Clear Parent Use to restore ordinary nearest-hit blocking, enable direct Interaction, or reparent; Save preserves the choice and Game Authoring Undo/Redo restores it. Play locks authored edits. Other nearer geometry continues to block, and hidden or disabled parent cannot be activated.
