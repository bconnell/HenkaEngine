# Mesh combination validation

Base commit 52b68834319a03ab8fff749a7af26047f235c51e. The first part supplies the active local space and retains its IDs. Other parts receive explicit ID mappings. Callers retain every source and own the returned candidate. The active instance still supplies its own default material.

The focused GCC C17 test passed with warnings as errors, AddressSanitizer and UndefinedBehaviorSanitizer. A translation of 1e30 exposed a collapsed edge before the guard was added. The regression requires rejection and empty output. All 23 injected allocation failures returned to the allocation baseline and allowed an immediate retry. The test also exercises mirrored winding, UVs, seams, loose edges, shared source data, rotated geometry, distinct material sections, file creation, overwrite refusal and reopening.

LeakSanitizer could not run under process tracing. Windows compilation, dense performance, editor selection, scene ownership transfer, history across capacity changes, and visible save, reopen and playback acceptance remain open. No scene consumes the candidate yet.
