#ifndef SANDBOX3D_NATIVE_AUTHORING_REGISTRY_H
#define SANDBOX3D_NATIVE_AUTHORING_REGISTRY_H

#include "object_authoring_tools.h"
#include "../../engine/src/core/checked.h"

#include <henka/memory.h>
#include <string.h>

typedef struct sandbox3d_authoring_physics_binding
{
    sandbox3d_authoring_object* object;
    henka_physics_body_id body;
} sandbox3d_authoring_physics_binding;

/* Editor objects and optional physics bindings share an addressable slot
 * capacity, not an unrelated native asset-format part limit. Reserve both
 * before publication; a failed allocation leaves old slots untouched.
 * Eight is the initial allocation granularity, never a capacity ceiling. */
static inline bool sandbox3d_authoring_registry_reserve(
    sandbox3d_authoring_object*** owners,sandbox3d_authoring_physics_binding** bindings,
    size_t* old_capacity,size_t required)
{
    if(!owners||!bindings||!old_capacity) return false;
    if(required<=*old_capacity) return true;
    const size_t element_size=sizeof(**owners)>sizeof(**bindings)?sizeof(**owners):sizeof(**bindings);
    size_t capacity;
    if(!henka_checked_array_capacity(*old_capacity,required,8U,element_size,SIZE_MAX,&capacity))
        return false;
    sandbox3d_authoring_object** new_owners=henka_calloc(capacity,sizeof(*new_owners));
    sandbox3d_authoring_physics_binding* new_bindings=henka_calloc(capacity,sizeof(*new_bindings));
    if(!new_owners||!new_bindings)
    {henka_free(new_owners);henka_free(new_bindings);return false;}
    if(*old_capacity)
    {
        memcpy(new_owners,*owners,*old_capacity*sizeof(*new_owners));
        memcpy(new_bindings,*bindings,*old_capacity*sizeof(*new_bindings));
    }
    henka_free(*owners);henka_free(*bindings);
    *owners=new_owners;*bindings=new_bindings;*old_capacity=capacity;
    return true;
}
#endif
