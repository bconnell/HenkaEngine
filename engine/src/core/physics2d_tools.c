#include <henka/physics2d_tools.h>
#include <henka/scene2d.h>
#include <math.h>
#include <string.h>

static bool edit_joint(henka_world2d_edit_kind kind)
{
    return kind==HENKA_WORLD2D_JOINT_UPSERT || kind==HENKA_WORLD2D_JOINT_ERASE;
}
static bool edit_erase(henka_world2d_edit_kind kind)
{
    return kind==HENKA_WORLD2D_BODY_ERASE || kind==HENKA_WORLD2D_JOINT_ERASE;
}
static size_t body_lower(const henka_world2d* w,uint64_t id)
{
    size_t i=0U;
    while (i<w->body_count && w->bodies[i].id<id) ++i;
    return i;
}
static size_t joint_lower(const henka_world2d* w,uint64_t id)
{
    size_t i=0U;
    while (i<w->joint_count && w->joints[i].id<id) ++i;
    return i;
}
static henka_result apply_one(henka_world2d* w,const henka_world2d_edit* edit)
{
    if (edit_joint(edit->kind))
    {
        size_t i=joint_lower(w,edit->id);
        bool present=i<w->joint_count && w->joints[i].id==edit->id;
        if (edit_erase(edit->kind))
        {
            if (!present) return HENKA_ERROR_INVALID_STATE;
            if (i+1U<w->joint_count)
                memmove(&w->joints[i],&w->joints[i+1U],(w->joint_count-i-1U)*sizeof(w->joints[0]));
            --w->joint_count; w->joints[w->joint_count]=(henka_world2d_joint){0};
        }
        else
        {
            if (!present)
            {
                if (w->joint_count==HENKA_WORLD2D_MAX_JOINTS) return HENKA_ERROR_LIMIT;
                if (i<w->joint_count)
                    memmove(&w->joints[i+1U],&w->joints[i],(w->joint_count-i)*sizeof(w->joints[0]));
                ++w->joint_count;
            }
            w->joints[i]=edit->value.joint;
        }
    }
    else
    {
        size_t i=body_lower(w,edit->id);
        bool present=i<w->body_count && w->bodies[i].id==edit->id;
        if (edit_erase(edit->kind))
        {
            if (!present) return HENKA_ERROR_INVALID_STATE;
            if (i+1U<w->body_count)
                memmove(&w->bodies[i],&w->bodies[i+1U],(w->body_count-i-1U)*sizeof(w->bodies[0]));
            --w->body_count; w->bodies[w->body_count]=(henka_world2d_body){0};
        }
        else
        {
            if (!present)
            {
                if (w->body_count==HENKA_WORLD2D_MAX_BODIES) return HENKA_ERROR_LIMIT;
                if (i<w->body_count)
                    memmove(&w->bodies[i+1U],&w->bodies[i],(w->body_count-i)*sizeof(w->bodies[0]));
                ++w->body_count;
            }
            w->bodies[i]=edit->value.body;
        }
    }
    return HENKA_SUCCESS;
}
henka_result henka_world2d_apply_edits(henka_world2d* w,henka_world2d* scratch,
    const henka_world2d_config* config,const henka_world2d_edit* edits,size_t count)
{
    if (!scratch || scratch==w || count>HENKA_WORLD2D_MAX_EDITS || (count && !edits) ||
        henka_world2d_validate(w,config)!=HENKA_SUCCESS) return HENKA_ERROR_INVALID_ARGUMENT;
    for (size_t i=0U;i<count;++i)
    {
        const henka_world2d_edit* e=&edits[i];
        if (!e->id || e->kind<HENKA_WORLD2D_BODY_UPSERT || e->kind>HENKA_WORLD2D_JOINT_ERASE)
            return HENKA_ERROR_INVALID_ARGUMENT;
        if (i)
        {
            bool before=edit_joint(edits[i-1U].kind),after=edit_joint(e->kind);
            if ((before && !after) || (before==after && edits[i-1U].id>=e->id))
                return HENKA_ERROR_INVALID_ARGUMENT;
        }
        if (!edit_erase(e->kind) && (edit_joint(e->kind) ? e->value.joint.id : e->value.body.id)!=e->id)
            return HENKA_ERROR_INVALID_ARGUMENT;
    }
    if (!count) return HENKA_SUCCESS;
    *scratch=*w;
    for (unsigned int pass=0U;pass<2U;++pass)
        for (size_t i=0U;i<count;++i)
        {
            henka_result r;
            if (edit_erase(edits[i].kind)!=(pass==0U)) continue;
            r=apply_one(scratch,&edits[i]);
            if (r!=HENKA_SUCCESS) return r;
        }
    scratch->warm_count=0U; scratch->warm_dt=0.0f;
    memset(scratch->warm_contacts,0,sizeof(scratch->warm_contacts));
    if (henka_world2d_validate(scratch,config)!=HENKA_SUCCESS) return HENKA_ERROR_INVALID_ARGUMENT;
    *w=*scratch; return HENKA_SUCCESS;
}

static bool overlay_point(henka_vec2 p)
{
    return isfinite(p.x) && isfinite(p.y) && fabsf(p.x)<=1000000.0f && fabsf(p.y)<=1000000.0f;
}
static henka_vec4 overlay_color(henka_world2d_debug_kind kind)
{
    switch (kind)
    {
        case HENKA_WORLD2D_DEBUG_STATIC: return (henka_vec4){0.45f,0.65f,1,0.85f};
        case HENKA_WORLD2D_DEBUG_DYNAMIC: return (henka_vec4){0.2f,1,0.35f,0.85f};
        case HENKA_WORLD2D_DEBUG_SLEEPING: return (henka_vec4){0.6f,0.6f,0.6f,0.85f};
        case HENKA_WORLD2D_DEBUG_TRIGGER: return (henka_vec4){1,0.5f,0.1f,0.85f};
        case HENKA_WORLD2D_DEBUG_JOINT: return (henka_vec4){0.85f,0.3f,1,0.9f};
        case HENKA_WORLD2D_DEBUG_VELOCITY: return (henka_vec4){0.1f,1,1,0.9f};
        case HENKA_WORLD2D_DEBUG_CONTACT: return (henka_vec4){1,0.2f,0.2f,0.95f};
        case HENKA_WORLD2D_DEBUG_KINEMATIC: return (henka_vec4){0.2f,0.9f,1,0.9f};
        case HENKA_WORLD2D_DEBUG_ONE_WAY: return (henka_vec4){1,0.75f,0.2f,1};
        default: return (henka_vec4){0,0,0,0};
    }
}
static henka_result overlay_item(const henka_world2d_debug_line* line,
    const henka_world2d_overlay_config* config,size_t part,size_t parts,size_t index,
    henka_sprite2d_item* out)
{
    henka_sprite2d_item item={0};
    henka_scene2d_transform transform;
    double dx=(double)line->second.x-line->first.x,dy=(double)line->second.y-line->first.y;
    double center=((double)part+0.5)/(double)parts;
    transform.position=(henka_vec2){(float)(line->first.x+dx*center),(float)(line->first.y+dy*center)};
    transform.rotation_radians=(float)atan2(dy,dx);
    transform.scale=(henka_vec2){(float)fmax(0.0001,hypot(dx,dy)/(double)parts),config->thickness};
    transform.depth=config->depth;
    if (henka_scene2d_transform_encode(&transform,&item.world)!=HENKA_SUCCESS)
        return HENKA_ERROR_INVALID_ARGUMENT;
    item.region=(henka_sprite2d_region){1,1,0,0,1,1,1.0f,{0.5f,0.5f},false,false,config->texture_vertically_flipped};
    item.tint=overlay_color(line->kind);
    item.entity_id=config->entity_id_base+(uint64_t)index;
    item.texture_key=config->white_texture_key; item.layer=config->layer; item.order=config->order;
    item.visible=true;
    if (henka_sprite2d_validate_item(&item)!=HENKA_SUCCESS) return HENKA_ERROR_INVALID_ARGUMENT;
    *out=item; return HENKA_SUCCESS;
}
henka_result henka_world2d_debug_sprites(const henka_world2d_debug_line* lines,size_t count,
    const henka_world2d_overlay_config* c,henka_sprite2d_item* items,size_t capacity,size_t* required)
{
    size_t used=0U;
    if (!required || (!items && capacity) || !c || !c->white_texture_key || !c->entity_id_base ||
        !isfinite(c->thickness) || c->thickness<0.0001f || c->thickness>1000.0f ||
        !isfinite(c->depth) || fabsf(c->depth)>1000000.0f ||
        count>HENKA_WORLD2D_DEBUG_MAX_LINES || (count && !lines)) return HENKA_ERROR_INVALID_ARGUMENT;
    /* Validate every emitted item, including subdivision and ID range,
     * before writing any caller-visible draw data. */
    for (size_t pass=0U;pass<2U;++pass)
    {
        used=0U;
        for (size_t i=0U;i<count;++i)
        {
            const henka_world2d_debug_line* line=&lines[i];
            double length;
            size_t parts;
            if (!line->first_id || !overlay_point(line->first) || !overlay_point(line->second) ||
                line->kind<HENKA_WORLD2D_DEBUG_STATIC || line->kind>HENKA_WORLD2D_DEBUG_ONE_WAY)
                return HENKA_ERROR_INVALID_ARGUMENT;
            length=hypot((double)line->second.x-line->first.x,(double)line->second.y-line->first.y);
            if (length<=1e-7) continue;
            parts=(size_t)ceil(length/10000.0);
            if (parts>HENKA_SPRITE2D_MAX_DRAWS-used ||
                (uint64_t)(used+parts-1U)>UINT64_MAX-c->entity_id_base) return HENKA_ERROR_LIMIT;
            for (size_t part=0U;part<parts;++part)
            {
                henka_sprite2d_item item;
                henka_result result=overlay_item(line,c,part,parts,used,&item);
                if (result!=HENKA_SUCCESS) return result;
                if (pass) items[used]=item;
                ++used;
            }
        }
        if (!pass)
        {
            *required=used;
            if (!items) return HENKA_SUCCESS;
            if (capacity<used) return HENKA_ERROR_LIMIT;
        }
    }
    return HENKA_SUCCESS;
}
