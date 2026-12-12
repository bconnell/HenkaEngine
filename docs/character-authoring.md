# Native 3D character production (staged)

## Skeletal rest hierarchy

The headless runtime exports `henka/skeleton.h` and `henka/skeleton_asset.h` through its umbrella header. A zero-initialized skeleton is an empty authoring draft. Append, replace and remove-last operations validate the candidate hierarchy. Joint indices are ordered and stable under those operations; a parent must precede its child, so cycles are rejected. Multiple roots are supported. Unique ASCII names, positive bone lengths, finite translations and unit rigid rotations are mandatory. Local +Y defines bone direction.

At most 128 joints are supported. A pose contains local transforms for the same ordered joints. Evaluation composes local rigid transforms with double-precision intermediate rotation and translation and emits column-major rest-global, pose-global and skin matrices. Skin matrices are posed global times inverse rest global; a null pose yields the exact identity skin palette. Nonunit scales, nonunit rotations, nonfinite values and unrepresentable global transforms are rejected. The output palette remains untouched on failure.

The version 1 skeleton settings record stores every joint name and exact binary32 rest fields as hexadecimal words. No native struct padding, pointer or platform-sized integer is serialized. File publication uses the existing atomic settings owner; loading validates the complete hierarchy and evaluability before publishing. Trusted caller-selected asset paths are required. The independent skeleton does not yet participate in Scene Document, asset-manager identities or editor undo. Dependent binding and clip migration is explicit; callers must not reinterpret old joint indices after removing joints.

The standalone `henka_skeleton_tests` target contains analytic hierarchy, rotation/inverse-bind, invalid edit, capacity, overflow and malformed settings coverage. Native execution is pending. No persistent editor rig, skinning, timeline or Play acceptance is claimed by this slice.
