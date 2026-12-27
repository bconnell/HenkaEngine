-- Native Play interaction lifecycle regression. Only a targeted OnInteract
-- signal changes these values; input polling is deliberately absent.
function OnInteract(other_entity, event_type)
    local count, present = State.GetI32(201)
    if not present then count = 0 end
    State.SetI32(201, count + 1)
    State.SetI32(202, event_type)
    State.SetI32(203, other_entity)
end
