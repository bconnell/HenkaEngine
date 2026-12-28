# Explicit standalone player progress

Legacy standalone Play remains a read-only project run. Progress is separately
opted in at launch:

```text
HenkaSandbox3D --play-project <project-directory> --progress shop-project chapter
```

Choose a unique, persistent project ID (lowercase ASCII letters, digits,
hyphens or underscores, 1–64 characters) and a normal save slot (1–64 ASCII
letters, digits, hyphens or underscores; reserved names rejected). Use the same
ID and slot when returning to this project. The actual startup scene is matched
against the existing project catalog and its canonical path binds the save.
A different project or scene cannot reinterpret the same slot's local IDs.

## Save and exit

With progress opted in, press **Escape outside dialogue after a successful
frame** to save and exit. Escape inside dialogue cancels it, as before; press
Escape again outside dialogue to save. Closing the window, ordinary OS quit,
SIGTERM, a crash, an unsuccessful frame, a failed callback or failed Stop do
not save. The player reports new/restored, saved, not saved or an explicit
error. The check-only command cannot opt into progress or write a slot.

The runtime loads before Play creates its cloned State and before any Lua
OnStart callback. Missing slot starts a new session; invalid identity,
corrupt/version-incompatible checkpoint, inaccessible data or busy slot
fails closed before gameplay. Post-Stop save uses the retained typed Play
State only when Stop and the preceding session were successful. No authored
scene, project manifest, asset or editor `.hstate` is changed.

## User-data authority

The desktop preference root is SDL's actual per-user `Henka/Player` directory
(Windows roaming application data or Linux XDG data directory, falling back
to the home data directory). This opt-in path does not use the executable's
ordinary `user` folder. The candidate directory is checked for physical
ancestor or alias overlap with the authored project before SDL creates it, and
the actual returned directory is checked again. Unsupported desktop root
resolution fails rather than guessing. On Windows, the existing HCP1 narrow
filesystem path must be losslessly representable; otherwise the player fails
closed rather than writing through a different native path.

Storage is `saves/<slot>.save`, the existing [HCP1 checkpoint](script-state-restart-checkpoint.md).
A single cooperating player owns `saves/<slot>.save.lock` for its lifetime:
Windows exclusive-share handle or POSIX nonblocking flock. A second player
fails immediately; process death releases OS ownership. The empty file is
intentionally retained to avoid a remove/recreate inode race. Nonregular,
reparse/symlink, multiply linked or nonempty sentinels are rejected. Existing
foreign files are not deleted, replaced or truncated. This is a cooperative
single-writer mechanism for a trusted per-user root, not a cross-process
security sandbox.

## Scope

This is scene-local typed State restart, not complete campaign or world
serialization. It does not persist dialogue cursors, physics pose, transient VM-local values,
camera pose, or inventory beyond the existing authored typed State.
[Standalone authored scene routes](project-scene-routes.md) opt into HCP2
visited-scene snapshots and explicit scene transitions; nonroute projects
continue to use HCP1. No broad cross-scene campaign State authority is added.
