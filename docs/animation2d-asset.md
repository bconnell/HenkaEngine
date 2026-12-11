# 2D Animation Graph Assets

HAG2 is the versioned file format for bounded 2D animation graph definitions. Playback timing and state-transition behavior are defined by the 2D runtime APIs.

## Format

HAG2 version 1 is a bounded little-endian format. It stores graph states, atlas-region frame references, frame durations, transition conditions, priorities, and a CRC32 integrity value. The checksum detects accidental corruption; it does not authenticate the file.

The format stores stable region identities rather than texture pointers. A consuming application remains responsible for resolving atlas regions and keeping the referenced graph storage alive during playback.

## API and ownership

The public API provides inspection, decoding, encoding, and confined file operations. Inspection validates the complete input and reports the required storage counts. Decoding validates the graph and destination capacity before writing caller-owned arrays. The decoded graph borrows those arrays; callers must keep them alive and disjoint from the input and output storage.

Encoding can report the required size before writing. The format contains no native pointers and the codec performs no hidden allocations.

## File persistence

File reads use caller-provided scratch storage and validate the complete file before publishing its size and graph counts. File operations use a trusted root and a confined relative path. Saving creates an exclusive sibling temporary file and replaces the destination atomically after writing.

The file API does not provide a symlink sandbox or a power-loss durability guarantee. Existing temporary files not owned by the current save operation are preserved.

## Scope

HAG2 persists graph definitions; it does not by itself provide atlas import, asset-manager binding, editor graph authoring, scene playback orchestration, or a complete 2D game workflow. See [2D Runtime Foundations](2d-foundation.md) for the current integration boundary.
