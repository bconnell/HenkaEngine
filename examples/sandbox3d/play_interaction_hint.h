#ifndef SANDBOX3D_PLAY_INTERACTION_HINT_H
#define SANDBOX3D_PLAY_INTERACTION_HINT_H

#include <math.h>
#include <stdio.h>
#include <henka/engine.h>
#include <henka/input.h>
#include <henka/scene.h>
#include <henka/ui.h>

/* One visual hint for the editor and standalone player. Presentation
 * receives an already admitted target and never dispatches gameplay. */
static inline henka_result sandbox3d_draw_interaction_hint(henka_engine* engine,
    henka_ui_context* ui,henka_viewport viewport,const henka_interaction_desc* interaction)
{
    if (!engine || !ui || !interaction || viewport.width<=72 || viewport.height<=84)
        return HENKA_ERROR_LIMIT;
    const float width=fminf((float)viewport.width-24.0f,360.0f);
    const henka_ui_rect bounds={(float)viewport.x+((float)viewport.width-width)*0.5f,
        (float)(viewport.y+viewport.height)-68.0f,width,44.0f};
    const char* key=NULL;
    char binding[64];
    if (henka_input_get_action_key_binding_count(engine,HENKA_INPUT_ACTION_INTERACT)!=0U)
        key=henka_input_key_get_name(henka_input_get_action_key_binding(engine,HENKA_INPUT_ACTION_INTERACT,0U));
    else if (henka_input_get_action_mouse_button_binding_count(engine,HENKA_INPUT_ACTION_INTERACT)!=0U)
        key=henka_input_mouse_button_get_name(henka_input_get_action_mouse_button_binding(engine,HENKA_INPUT_ACTION_INTERACT,0U));
    snprintf(binding,sizeof(binding),"%s%s",key?"Interact: ":"",key?key:"Interact (unbound)");
    return henka_ui_overlay_hint(ui,bounds,
        interaction->prompt && interaction->prompt[0] ? interaction->prompt : "Interact",binding);
}

#endif
