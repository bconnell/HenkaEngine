#include "platform_gamepad.h"
#include <math.h>

typedef struct henka_gamepad_button_mapping
{
    SDL_GamepadButton button;
    uint32_t flag;
} henka_gamepad_button_mapping;

static const henka_gamepad_button_mapping henka_gamepad_buttons[] = {
    {SDL_GAMEPAD_BUTTON_SOUTH,HENKA_GAMEPAD_SOUTH},
    {SDL_GAMEPAD_BUTTON_EAST,HENKA_GAMEPAD_EAST},
    {SDL_GAMEPAD_BUTTON_WEST,HENKA_GAMEPAD_WEST},
    {SDL_GAMEPAD_BUTTON_NORTH,HENKA_GAMEPAD_NORTH},
    {SDL_GAMEPAD_BUTTON_BACK,HENKA_GAMEPAD_BACK},
    {SDL_GAMEPAD_BUTTON_START,HENKA_GAMEPAD_START},
    {SDL_GAMEPAD_BUTTON_LEFT_STICK,HENKA_GAMEPAD_LEFT_STICK},
    {SDL_GAMEPAD_BUTTON_RIGHT_STICK,HENKA_GAMEPAD_RIGHT_STICK},
    {SDL_GAMEPAD_BUTTON_LEFT_SHOULDER,HENKA_GAMEPAD_LEFT_SHOULDER},
    {SDL_GAMEPAD_BUTTON_RIGHT_SHOULDER,HENKA_GAMEPAD_RIGHT_SHOULDER},
    {SDL_GAMEPAD_BUTTON_DPAD_UP,HENKA_GAMEPAD_DPAD_UP},
    {SDL_GAMEPAD_BUTTON_DPAD_DOWN,HENKA_GAMEPAD_DPAD_DOWN},
    {SDL_GAMEPAD_BUTTON_DPAD_LEFT,HENKA_GAMEPAD_DPAD_LEFT},
    {SDL_GAMEPAD_BUTTON_DPAD_RIGHT,HENKA_GAMEPAD_DPAD_RIGHT}
};

static uint32_t henka_gamepad_flag(SDL_GamepadButton button)
{
    for (size_t i=0;i<sizeof(henka_gamepad_buttons)/sizeof(henka_gamepad_buttons[0]);++i)
        if(henka_gamepad_buttons[i].button==button) return henka_gamepad_buttons[i].flag;
    return 0U;
}

henka_result henka_input_condition_gamepad_stick(henka_vec2 raw,float dead_zone,
    float response_exponent,henka_vec2* out)
{
    if (out==NULL || !isfinite(raw.x) || !isfinite(raw.y) ||
        fabsf(raw.x)>1.0f || fabsf(raw.y)>1.0f ||
        !isfinite(dead_zone) || dead_zone<0.0f || dead_zone>=1.0f ||
        !isfinite(response_exponent) || response_exponent<1.0f)
        return HENKA_ERROR_INVALID_ARGUMENT;
    const double length=hypot((double)raw.x,(double)raw.y);
    henka_vec2 candidate={0};
    if(length>(double)dead_zone)
    {
        const double magnitude=fmin(1.0,length);
        const double level=pow((magnitude-dead_zone)/(1.0-dead_zone),response_exponent)/length;
        candidate=(henka_vec2){(float)((double)raw.x*level),(float)((double)raw.y*level)};
    }
    *out=candidate;
    return HENKA_SUCCESS;
}

void henka_platform_gamepad_initialize(henka_platform_gamepad* gamepad)
{
    if(gamepad==NULL)return;
    *gamepad=(henka_platform_gamepad){0};
    gamepad->available=SDL_InitSubSystem(SDL_INIT_GAMEPAD);
    gamepad->automatic=true;
    gamepad->rescan=gamepad->available;
}

void henka_platform_gamepad_disarm(henka_platform_gamepad* gamepad)
{
    if(gamepad==NULL)return;
    gamepad->armed=false;
    gamepad->previous_down=0U;
    gamepad->raw_hat_down=0U;
    gamepad->event_pressed=0U;
    gamepad->event_released=0U;
}

static void henka_platform_gamepad_close(henka_platform_gamepad* gamepad)
{
    if(gamepad->handle!=NULL) SDL_CloseGamepad(gamepad->handle);
    gamepad->handle=NULL;
    if(gamepad->raw_handle!=NULL)SDL_CloseJoystick(gamepad->raw_handle);
    gamepad->raw_handle=NULL;
    henka_platform_gamepad_disarm(gamepad);
}

void henka_platform_gamepad_destroy(henka_platform_gamepad* gamepad)
{
    if(gamepad==NULL)return;
    henka_platform_gamepad_close(gamepad);
    if(gamepad->available) SDL_QuitSubSystem(SDL_INIT_GAMEPAD);
    *gamepad=(henka_platform_gamepad){0};
}

henka_result henka_platform_gamepad_list(const henka_platform_gamepad* gamepad,uint32_t* ids,size_t capacity,size_t* out_count)
{
    if(gamepad==NULL||out_count==NULL||(ids==NULL&&capacity!=0U))
        return HENKA_ERROR_INVALID_ARGUMENT;
    if(!gamepad->available) return HENKA_ERROR_INVALID_STATE;
    int count=0;
    SDL_JoystickID* devices=SDL_GetGamepads(&count);
    if(devices==NULL) return HENKA_ERROR_PLATFORM;
    if(count<0){SDL_free(devices);return HENKA_ERROR_PLATFORM;}
    *out_count=(size_t)count;
    if(ids!=NULL && capacity<(size_t)count){SDL_free(devices);return HENKA_ERROR_LIMIT;}
    if(ids!=NULL)for(int i=0;i<count;++i)ids[i]=(uint32_t)devices[i];
    SDL_free(devices);
    return HENKA_SUCCESS;
}

henka_result henka_platform_gamepad_select(henka_platform_gamepad* gamepad,uint32_t id)
{
    if(gamepad==NULL)return HENKA_ERROR_INVALID_ARGUMENT;
    if(!gamepad->available)return HENKA_ERROR_INVALID_STATE;
    if(id==0U)
    {
        if(gamepad->raw_handle!=NULL)henka_platform_gamepad_close(gamepad);
        gamepad->automatic=true;gamepad->rescan=true;
        henka_platform_gamepad_disarm(gamepad);
        return HENKA_SUCCESS;
    }
    if(gamepad->handle!=NULL && SDL_GetGamepadID(gamepad->handle)==id && SDL_GamepadConnected(gamepad->handle))
    {
        gamepad->automatic=false;
        return HENKA_SUCCESS;
    }
    if(!SDL_IsGamepad(id))return HENKA_ERROR_INVALID_ARGUMENT;
    SDL_Gamepad* candidate=SDL_OpenGamepad(id);
    if(candidate==NULL)return HENKA_ERROR_PLATFORM;
    henka_platform_gamepad_close(gamepad);
    gamepad->handle=candidate;
    gamepad->automatic=false;
    return HENKA_SUCCESS;
}

henka_result henka_platform_controller_list(const henka_platform_gamepad* gamepad,uint32_t* ids,size_t capacity,size_t* out_count)
{
    if(gamepad==NULL||out_count==NULL||(ids==NULL&&capacity!=0U))return HENKA_ERROR_INVALID_ARGUMENT;
    if(!gamepad->available)return HENKA_ERROR_INVALID_STATE;
    int count=0;
    SDL_JoystickID* devices=SDL_GetJoysticks(&count);
    if(devices==NULL)return HENKA_ERROR_PLATFORM;
    if(count<0){SDL_free(devices);return HENKA_ERROR_PLATFORM;}
    *out_count=(size_t)count;
    if(ids!=NULL&&capacity<(size_t)count){SDL_free(devices);return HENKA_ERROR_LIMIT;}
    if(ids!=NULL)for(int i=0;i<count;++i)ids[i]=(uint32_t)devices[i];
    SDL_free(devices);
    return HENKA_SUCCESS;
}

henka_result henka_platform_controller_read(const henka_platform_gamepad* gamepad,bool admitted,
    uint32_t id,henka_raw_controller_info* info,int16_t* axes,size_t axis_capacity,
    uint8_t* buttons,size_t button_capacity,uint8_t* hats,size_t hat_capacity)
{
    if(gamepad==NULL||id==0U||info==NULL||(axes==NULL&&axis_capacity!=0U)||
        (buttons==NULL&&button_capacity!=0U)||(hats==NULL&&hat_capacity!=0U))return HENKA_ERROR_INVALID_ARGUMENT;
    if(!gamepad->available)return HENKA_ERROR_INVALID_STATE;
    const bool metadata=!axes&&!buttons&&!hats;
    if(!metadata&&!admitted)return HENKA_ERROR_INVALID_STATE;
    henka_result result=HENKA_ERROR_PLATFORM;
    SDL_LockJoysticks();
    SDL_Joystick* joystick=SDL_OpenJoystick(id);
    if(joystick==NULL){SDL_UnlockJoysticks();return result;}
    const int na=SDL_GetNumJoystickAxes(joystick),nb=SDL_GetNumJoystickButtons(joystick),nh=SDL_GetNumJoystickHats(joystick);
    if(na<0||nb<0||nh<0||!SDL_JoystickConnected(joystick))goto done;
    henka_raw_controller_info candidate={0};
    candidate.device_id=id;candidate.vendor_id=SDL_GetJoystickVendor(joystick);
    candidate.product_id=SDL_GetJoystickProduct(joystick);candidate.mapped=SDL_IsGamepad(id);
    SDL_GUIDToString(SDL_GetJoystickGUID(joystick),candidate.guid,(int)sizeof(candidate.guid));
    candidate.axis_count=(size_t)na;candidate.button_count=(size_t)nb;candidate.hat_count=(size_t)nh;
    if(!metadata&&((size_t)na>axis_capacity||(size_t)nb>button_capacity||(size_t)nh>hat_capacity))
    {result=HENKA_ERROR_LIMIT;goto done;}
    if(!metadata)
    {
        for(int i=0;i<na;++i)axes[i]=SDL_GetJoystickAxis(joystick,i);
        for(int i=0;i<nb;++i)buttons[i]=SDL_GetJoystickButton(joystick,i)?1U:0U;
        for(int i=0;i<nh;++i)hats[i]=SDL_GetJoystickHat(joystick,i);
    }
    *info=candidate;result=HENKA_SUCCESS;
done:
    SDL_CloseJoystick(joystick);SDL_UnlockJoysticks();return result;
}

henka_result henka_platform_controller_select_raw(henka_platform_gamepad* gamepad,
    uint32_t id,const henka_raw_controller_layout* layout)
{
    if(gamepad==NULL||id==0U||layout==NULL||
        (layout->inverted_axis_mask&~UINT32_C(15))!=0U)return HENKA_ERROR_INVALID_ARGUMENT;
    if(!gamepad->available)return HENKA_ERROR_INVALID_STATE;
    SDL_LockJoysticks();
    SDL_Joystick* candidate=SDL_OpenJoystick(id);
    if(candidate==NULL){SDL_UnlockJoysticks();return HENKA_ERROR_PLATFORM;}
    const int na=SDL_GetNumJoystickAxes(candidate),nb=SDL_GetNumJoystickButtons(candidate),nh=SDL_GetNumJoystickHats(candidate);
    bool valid=na>=0&&nb>=0&&nh>=0&&SDL_JoystickConnected(candidate);
    for(size_t i=0;i<HENKA_RAW_CONTROLLER_STICK_AXIS_COUNT&&valid;++i)
    {
        const int axis=layout->stick_axes[i];
        if(axis<0||axis>=na)valid=false;
        for(size_t j=0;j<i;++j)if(axis==layout->stick_axes[j])valid=false;
    }
    if(layout->dpad_hat< -1||layout->dpad_hat>=nh)valid=false;
    for(size_t i=0;i<HENKA_RAW_CONTROLLER_BUTTON_COUNT&&valid;++i)
    {
        const int button=layout->buttons[i];
        if(button< -1||button>=nb||(i>=10U&&layout->dpad_hat>=0&&button>=0))valid=false;
        if(button>=0)for(size_t j=0;j<i;++j)if(button==layout->buttons[j])valid=false;
    }
    if(!valid){SDL_CloseJoystick(candidate);SDL_UnlockJoysticks();return HENKA_ERROR_INVALID_ARGUMENT;}
    henka_platform_gamepad_close(gamepad);
    gamepad->raw_handle=candidate;gamepad->raw_layout=*layout;gamepad->automatic=false;
    SDL_UnlockJoysticks();return HENKA_SUCCESS;
}

static uint32_t henka_controller_hat_flags(uint8_t hat)
{
    return ((hat&SDL_HAT_UP)?HENKA_GAMEPAD_DPAD_UP:0U)|
        ((hat&SDL_HAT_DOWN)?HENKA_GAMEPAD_DPAD_DOWN:0U)|
        ((hat&SDL_HAT_LEFT)?HENKA_GAMEPAD_DPAD_LEFT:0U)|
        ((hat&SDL_HAT_RIGHT)?HENKA_GAMEPAD_DPAD_RIGHT:0U);
}

static void henka_platform_gamepad_try_automatic(henka_platform_gamepad* gamepad)
{
    if(!gamepad->available||!gamepad->automatic||!gamepad->rescan||gamepad->handle!=NULL||gamepad->raw_handle!=NULL)return;
    gamepad->rescan=false;
    int count=0;
    SDL_JoystickID* devices=SDL_GetGamepads(&count);
    if(devices==NULL)return;
    /* Select an actual admitted mapped device once. Never switch between
     * held controllers based on strongest input. Hotplug retries discovery. */
    for(int i=0;i<count&&gamepad->handle==NULL;++i)
        gamepad->handle=SDL_OpenGamepad(devices[i]);
    SDL_free(devices);
    if(gamepad->handle!=NULL)henka_platform_gamepad_disarm(gamepad);
}

void henka_platform_gamepad_event(henka_platform_gamepad* gamepad,const SDL_Event* event,bool admitted)
{
    if(gamepad==NULL||event==NULL||!gamepad->available)return;
    if(event->type==SDL_EVENT_GAMEPAD_ADDED||event->type==SDL_EVENT_GAMEPAD_REMOVED||
        event->type==SDL_EVENT_GAMEPAD_REMAPPED)
    {
        gamepad->rescan=true;
        if(gamepad->handle!=NULL && SDL_GetGamepadID(gamepad->handle)==event->gdevice.which)
        {
            if(event->type==SDL_EVENT_GAMEPAD_REMOVED)henka_platform_gamepad_close(gamepad);
            else if(event->type==SDL_EVENT_GAMEPAD_REMAPPED)henka_platform_gamepad_disarm(gamepad);
        }
        return;
    }
    if(gamepad->raw_handle!=NULL)
    {
        const SDL_JoystickID id=SDL_GetJoystickID(gamepad->raw_handle);
        if(event->type==SDL_EVENT_JOYSTICK_REMOVED&&event->jdevice.which==id)
        {henka_platform_gamepad_close(gamepad);return;}
        if(!admitted||!gamepad->armed)return;
        if((event->type==SDL_EVENT_JOYSTICK_BUTTON_DOWN||event->type==SDL_EVENT_JOYSTICK_BUTTON_UP)&&event->jbutton.which==id)
        {
            for(size_t i=0;i<HENKA_RAW_CONTROLLER_BUTTON_COUNT;++i)
                if(gamepad->raw_layout.buttons[i]==(int)event->jbutton.button)
                {
                    const uint32_t flag=UINT32_C(1)<<i;
                    if(event->type==SDL_EVENT_JOYSTICK_BUTTON_DOWN)gamepad->event_pressed|=flag;
                    else gamepad->event_released|=flag;
                }
        }
        else if(event->type==SDL_EVENT_JOYSTICK_HAT_MOTION&&event->jhat.which==id&&
            gamepad->raw_layout.dpad_hat==(int)event->jhat.hat)
        {
            const uint32_t down=henka_controller_hat_flags(event->jhat.value);
            gamepad->event_pressed|=down&~gamepad->raw_hat_down;
            gamepad->event_released|=gamepad->raw_hat_down&~down;
            gamepad->raw_hat_down=down;
        }
        return;
    }
    if(!admitted||!gamepad->armed||gamepad->handle==NULL||
        (event->type!=SDL_EVENT_GAMEPAD_BUTTON_DOWN&&event->type!=SDL_EVENT_GAMEPAD_BUTTON_UP)||
        event->gbutton.which!=SDL_GetGamepadID(gamepad->handle))return;
    const uint32_t flag=henka_gamepad_flag((SDL_GamepadButton)event->gbutton.button);
    if(event->type==SDL_EVENT_GAMEPAD_BUTTON_DOWN)gamepad->event_pressed|=flag;
    else gamepad->event_released|=flag;
}

static float henka_gamepad_axis(Sint16 value)
{
    return value<0?(float)value/32768.0f:(float)value/32767.0f;
}

void henka_platform_gamepad_sample(henka_platform_gamepad* gamepad,bool admitted,henka_gamepad_snapshot* out)
{
    if(out==NULL)return;
    *out=(henka_gamepad_snapshot){0};
    if(gamepad==NULL||!gamepad->available)return;
    out->available=true;
    if(gamepad->handle!=NULL&&!SDL_GamepadConnected(gamepad->handle))
    {
        henka_platform_gamepad_close(gamepad);gamepad->rescan=true;
    }
    if(gamepad->raw_handle!=NULL&&!SDL_JoystickConnected(gamepad->raw_handle))
        henka_platform_gamepad_close(gamepad);
    henka_platform_gamepad_try_automatic(gamepad);
    if(gamepad->handle==NULL&&gamepad->raw_handle==NULL)return;
    out->connected=true;
    out->raw_calibrated=gamepad->raw_handle!=NULL;
    if(out->raw_calibrated)
    {
        out->device_id=SDL_GetJoystickID(gamepad->raw_handle);
        out->vendor_id=SDL_GetJoystickVendor(gamepad->raw_handle);
        out->product_id=SDL_GetJoystickProduct(gamepad->raw_handle);
    }
    else
    {
        out->device_id=SDL_GetGamepadID(gamepad->handle);
        out->vendor_id=SDL_GetGamepadVendor(gamepad->handle);
        out->product_id=SDL_GetGamepadProduct(gamepad->handle);
    }
    if(!admitted){henka_platform_gamepad_disarm(gamepad);return;}
    henka_vec2 raw_move={0},raw_look={0};float left=0.0f,right=0.0f;
    uint32_t down=0U;
    if(out->raw_calibrated)
    {
        float axis[HENKA_RAW_CONTROLLER_STICK_AXIS_COUNT];
        for(size_t i=0;i<HENKA_RAW_CONTROLLER_STICK_AXIS_COUNT;++i)
        {
            axis[i]=henka_gamepad_axis(SDL_GetJoystickAxis(gamepad->raw_handle,gamepad->raw_layout.stick_axes[i]));
            if((gamepad->raw_layout.inverted_axis_mask&(UINT32_C(1)<<i))!=0U)axis[i]=-axis[i];
        }
        raw_move=(henka_vec2){axis[0],axis[1]};raw_look=(henka_vec2){axis[2],axis[3]};
        for(size_t i=0;i<HENKA_RAW_CONTROLLER_BUTTON_COUNT;++i)
            if(gamepad->raw_layout.buttons[i]>=0&&SDL_GetJoystickButton(gamepad->raw_handle,gamepad->raw_layout.buttons[i]))
                down|=UINT32_C(1)<<i;
        if(gamepad->raw_layout.dpad_hat>=0)
        {
            gamepad->raw_hat_down=henka_controller_hat_flags(SDL_GetJoystickHat(gamepad->raw_handle,gamepad->raw_layout.dpad_hat));
            down|=gamepad->raw_hat_down;
        }
    }
    else
    {
        raw_move=(henka_vec2){henka_gamepad_axis(SDL_GetGamepadAxis(gamepad->handle,SDL_GAMEPAD_AXIS_LEFTX)),
            henka_gamepad_axis(SDL_GetGamepadAxis(gamepad->handle,SDL_GAMEPAD_AXIS_LEFTY))};
        raw_look=(henka_vec2){henka_gamepad_axis(SDL_GetGamepadAxis(gamepad->handle,SDL_GAMEPAD_AXIS_RIGHTX)),
            henka_gamepad_axis(SDL_GetGamepadAxis(gamepad->handle,SDL_GAMEPAD_AXIS_RIGHTY))};
        left=fmaxf(0.0f,henka_gamepad_axis(SDL_GetGamepadAxis(gamepad->handle,SDL_GAMEPAD_AXIS_LEFT_TRIGGER)));
        right=fmaxf(0.0f,henka_gamepad_axis(SDL_GetGamepadAxis(gamepad->handle,SDL_GAMEPAD_AXIS_RIGHT_TRIGGER)));
        for(size_t i=0;i<sizeof(henka_gamepad_buttons)/sizeof(henka_gamepad_buttons[0]);++i)
            if(SDL_GetGamepadButton(gamepad->handle,henka_gamepad_buttons[i].button))
                down|=henka_gamepad_buttons[i].flag;
    }
    henka_vec2 move={0},look={0};
    (void)henka_input_condition_gamepad_stick(raw_move,.16f,1.0f,&move);
    (void)henka_input_condition_gamepad_stick(raw_look,.16f,1.55f,&look);
    /* A device must first return to its neutral dead-zone after focus,
     * hotplug or remap. Held buttons/sticks cannot surprise gameplay. */
    if(!gamepad->armed)
    {
        if(move.x!=0.0f||move.y!=0.0f||look.x!=0.0f||look.y!=0.0f||left>.05f||right>.05f||down!=0U)return;
        gamepad->armed=true;
    }
    out->admitted=true;
    out->raw_move=raw_move;out->raw_look=raw_look;out->move=move;out->look=look;
    out->left_trigger=left;out->right_trigger=right;
    out->buttons_down=down;
    out->buttons_pressed=(down&~gamepad->previous_down)|gamepad->event_pressed;
    out->buttons_released=(gamepad->previous_down&~down)|gamepad->event_released;
    gamepad->previous_down=down;
    gamepad->event_pressed=gamepad->event_released=0U;
}
