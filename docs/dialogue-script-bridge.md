# Exact native dialogue consequence bridge

Standalone project dialogue now offers an opt-in script callback on the
authored interaction target. Existing `OnInteract(other_entity,event_type)`
is not replaced, renumbered or triggered again by a choice. Start still
opens the native dialogue; only successful native choice, end and cancel
transitions invoke the new `OnDialogue(event)` lifecycle for ordinary bindings.
Explicit non-interactable automatic-only bindings can separately opt into
STARTED callback dispatch within the same transaction.

The callback is a state-only consequence boundary. It dispatches through the
existing scene behavior runtime to the enabled behaviors attached to the
exact target rather than broadcasting to other entities.

## Lua record

```lua
function OnDialogue(event)
    -- Identifiers are canonical decimal strings, never Lua numbers.
    if event.kind == 2 and event.choice_id == "18446744073709551612" then
        assert(State.SetBool(101, true) == 0)
    end
end
```

| field | representation |
|---|---|
| `kind` | integer native event kind: 1 automatic START (opt-in only), 2 choice, 3 end, 4 cancel |
| `target_id` | exact authored Scene Document target ID, unsigned decimal string |
| `actor_id` | exact authored actor ID, or string `"0"` for camera-only observation |
| `graph_id` | exact native graph ID, unsigned decimal string |
| `revision` | exact native instance transition revision, unsigned decimal string |
| `from_node` | exact source node ID, unsigned decimal string |
| `choice_id` | exact selected choice ID, or `"0"` on cancel |
| `to_node` | exact destination node ID, or `"0"` on end/cancel |

The table is a callback-local Lua value; modifying it cannot mutate the native
dialogue event. String/table creation occurs under the bounded protected Lua
call, preserving IDs through `UINT64_MAX` without signed overflow or floating
point rounding. Native C behavior callbacks borrow the exact typed native
dialogue event inside the existing context; Lua is the initial game scripting
adapter. HenkaScript currently lacks runtime string/record support: scripts
without `OnDialogue` are deterministic no-ops; an explicitly declared HKS
`OnDialogue` fails closed rather than running with missing/truncated IDs.

## Claim and state transaction

Each loaded binding retains one consumer receipt scoped to its native
instance. The dialogue instance retains its exact latest transition receipt.
The bridge claims only an exact, adjacent revision; stale, duplicate, skipped
or edited events are rejected without invoking callbacks. Ordinary START advances the
receipt without invoking scripting, so reentry cannot replay a previous
choice. Explicit automatic START instead admits its host-only persistent
once claim inside the existing dual-State transaction, optionally dispatching
STARTED when authored. No new grant or state domain is created. A claimed callback is never automatically retried, including when a
consequence fails.

The existing typed Play State store is the sole persistent state authority.
A scoped temporary clone receives State API writes during the affected
behavior batch; successful completion publishes that candidate into the
original store identity. No new campaign store is introduced. Any failed
callback, instruction budget failure, failed State write or attempted other
host API rejects the whole candidate. Catching a prohibited call with Lua
`pcall` does not make the transaction valid. Transform, interaction, physics,
audio, input queries, event emission/consumption and other host APIs remain
outside this state-only callback contract. Existing lifecycle callbacks are
unchanged; their ordinary host API permissions and semantics remain as
before. No new external capability is granted.

On a claimed failure Play enters its existing paused-error path and
standalone playback stops; the old State store is retained. The native
dialogue cursor was already accepted by the UI before consequence dispatch;
this is not a promise of rollback of the UI cursor or Lua VM-local variables.
Rather than replay a partially executed callback, the failing Play run
terminates. Later independent lifecycle callbacks (e.g. Stop) keep their
existing behavior and are not part of this State transaction. Saving campaign
consequences remains the existing explicit state-save operation; no authored
project bytes are automatically edited.

## Validation and remaining scope

`henka_dialogue_script_bridge_tests` uses real authored Lua behavior
attachments with full-width IDs. It checks exact revision claims, forged or
replayed events, normal choice/end/cancel and reentry, targeted dispatch and
legacy OnInteract, state publication only after all target callbacks succeed,
rollback when a second callback fails, and rollback if a script catches a
prohibited API attempt. It also checks the explicit HKS limitation. The
standalone native project-player fixture verifies the production callback
reaches real Lua consequence handlers without extra OnInteract calls.

This is a reusable state consequence seam, not a finished inventory,
checkout, scene-transition, quest, or campaign-save policy. Those game-specific
integrations must be authored separately through existing authorities. No
private game content or dialogue was supplied.
