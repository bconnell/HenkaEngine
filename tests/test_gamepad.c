#include "../engine/src/platform/platform_gamepad.h"
#include <math.h>
#include <stdio.h>

#define CHECK(c) do { if(!(c)){fprintf(stderr,"gamepad line %d: %s\n",__LINE__,#c);goto done;} } while(0)

static void events(henka_platform_gamepad* pad,bool admitted)
{
    SDL_Event event;
    SDL_UpdateJoysticks();
    while(SDL_PollEvent(&event))henka_platform_gamepad_event(pad,&event,admitted);
}

static bool set_clear(SDL_Joystick* joystick)
{
    for(int i=0;i<SDL_GAMEPAD_AXIS_COUNT;++i)
        if(!SDL_SetJoystickVirtualAxis(joystick,i,
            i==SDL_GAMEPAD_AXIS_LEFT_TRIGGER||i==SDL_GAMEPAD_AXIS_RIGHT_TRIGGER?-32768:0))return false;
    for(int i=0;i<15;++i)if(!SDL_SetJoystickVirtualButton(joystick,i,false))return false;
    return true;
}

int main(void)
{
    henka_platform_gamepad pad={0};
    SDL_JoystickID first=0,second=0,raw_id=0;
    SDL_Joystick *a=NULL,*b=NULL,*raw=NULL;
    henka_gamepad_snapshot s={0};
    size_t count=0;
    int result=1;
    henka_vec2 conditioned={17,18};
    CHECK(henka_input_condition_gamepad_stick((henka_vec2){NAN,0},.16f,1.0f,&conditioned)==HENKA_ERROR_INVALID_ARGUMENT);
    CHECK(conditioned.x==17&&conditioned.y==18);
    CHECK(henka_input_condition_gamepad_stick((henka_vec2){.1f,.1f},.16f,1.0f,&conditioned)==HENKA_SUCCESS);
    CHECK(conditioned.x==0&&conditioned.y==0);
    CHECK(henka_input_condition_gamepad_stick((henka_vec2){1,1},.16f,1.55f,&conditioned)==HENKA_SUCCESS);
    CHECK(fabsf(hypotf(conditioned.x,conditioned.y)-1.0f)<.00001f);
    CHECK(fabsf(conditioned.x-conditioned.y)<.00001f);

    henka_platform_gamepad_initialize(&pad);
    CHECK(pad.available);
    SDL_VirtualJoystickDesc desc;
    SDL_INIT_INTERFACE(&desc);
    desc.type=SDL_JOYSTICK_TYPE_GAMEPAD;
    desc.vendor_id=0x1234;desc.product_id=0x5678;
    desc.name="Henka virtual mapped test gamepad";
    desc.naxes=SDL_GAMEPAD_AXIS_COUNT;desc.nbuttons=15;
    desc.axis_mask=(UINT32_C(1)<<SDL_GAMEPAD_AXIS_COUNT)-1U;
    desc.button_mask=(UINT32_C(1)<<15)-1U;
    first=SDL_AttachVirtualJoystick(&desc);CHECK(first!=0);
    desc.product_id=0x5679;
    second=SDL_AttachVirtualJoystick(&desc);CHECK(second!=0);
    a=SDL_OpenJoystick(first);b=SDL_OpenJoystick(second);CHECK(a!=NULL&&b!=NULL);
    CHECK(set_clear(a)&&set_clear(b));
    events(&pad,true);
    CHECK(henka_platform_gamepad_list(&pad,NULL,0,&count)==HENKA_SUCCESS&&count>=2);
    uint32_t untouched=0xdeadbeefU;
    CHECK(henka_platform_gamepad_list(&pad,&untouched,0,&count)==HENKA_ERROR_LIMIT&&untouched==0xdeadbeefU);
    CHECK(henka_platform_gamepad_select(&pad,first)==HENKA_SUCCESS);
    henka_platform_gamepad_sample(&pad,true,&s);
    CHECK(s.available&&s.connected&&s.device_id==first&&s.admitted&&s.buttons_down==0U);
    CHECK(s.vendor_id==0x1234&&s.product_id==0x5678);
    CHECK(henka_platform_gamepad_select(&pad,UINT32_MAX)==HENKA_ERROR_INVALID_ARGUMENT);
    CHECK(SDL_SetJoystickVirtualAxis(a,SDL_GAMEPAD_AXIS_LEFTX,16384));
    CHECK(SDL_SetJoystickVirtualAxis(a,SDL_GAMEPAD_AXIS_LEFTY,-16384));
    CHECK(SDL_SetJoystickVirtualAxis(a,SDL_GAMEPAD_AXIS_RIGHTX,8192));
    CHECK(SDL_SetJoystickVirtualButton(a,SDL_GAMEPAD_BUTTON_SOUTH,true));
    events(&pad,true);
    henka_platform_gamepad_sample(&pad,true,&s);
    CHECK(s.admitted&&s.device_id==first&&s.raw_move.x>.49f&&s.raw_move.y<-.49f);
    CHECK(s.move.x>.3f&&s.move.x<.5f&&s.look.x>0&&s.look.x<.1f);
    CHECK((s.buttons_down&HENKA_GAMEPAD_SOUTH)!=0U&&(s.buttons_pressed&HENKA_GAMEPAD_SOUTH)!=0U);
    henka_platform_gamepad_sample(&pad,true,&s);
    CHECK(s.buttons_pressed==0U&&(s.buttons_down&HENKA_GAMEPAD_SOUTH)!=0U);
    CHECK(SDL_SetJoystickVirtualButton(a,SDL_GAMEPAD_BUTTON_SOUTH,false));events(&pad,true);
    CHECK(SDL_SetJoystickVirtualButton(a,SDL_GAMEPAD_BUTTON_EAST,true));events(&pad,true);
    CHECK(SDL_SetJoystickVirtualButton(a,SDL_GAMEPAD_BUTTON_EAST,false));events(&pad,true);
    henka_platform_gamepad_sample(&pad,true,&s);
    CHECK((s.buttons_released&HENKA_GAMEPAD_SOUTH)!=0U&&
        (s.buttons_pressed&HENKA_GAMEPAD_EAST)!=0U&&(s.buttons_released&HENKA_GAMEPAD_EAST)!=0U&&
        (s.buttons_down&HENKA_GAMEPAD_EAST)==0U);
    henka_platform_gamepad_sample(&pad,false,&s);
    CHECK(s.connected&&!s.admitted&&s.move.x==0&&s.buttons_down==0U);
    henka_platform_gamepad_sample(&pad,true,&s);CHECK(!s.admitted&&s.move.x==0);
    CHECK(set_clear(a));events(&pad,true);
    henka_platform_gamepad_sample(&pad,true,&s);CHECK(s.admitted&&s.move.x==0&&s.buttons_pressed==0);
    /* Explicit switch clears owner and refuses a held stick from the new device. */
    CHECK(SDL_SetJoystickVirtualAxis(b,SDL_GAMEPAD_AXIS_LEFTX,25000));events(&pad,true);
    CHECK(henka_platform_gamepad_select(&pad,second)==HENKA_SUCCESS);
    henka_platform_gamepad_sample(&pad,true,&s);CHECK(s.device_id==second&&!s.admitted&&s.move.x==0);
    CHECK(set_clear(b));events(&pad,true);
    henka_platform_gamepad_sample(&pad,true,&s);CHECK(s.admitted&&s.device_id==second);
    SDL_CloseJoystick(b);b=NULL;CHECK(SDL_DetachVirtualJoystick(second));second=0;events(&pad,true);
    henka_platform_gamepad_sample(&pad,true,&s);CHECK(!s.connected&&s.device_id==0&&s.buttons_down==0);
    CHECK(henka_platform_gamepad_select(&pad,first)==HENKA_SUCCESS);
    henka_platform_gamepad_sample(&pad,true,&s);CHECK(s.connected&&s.admitted&&s.device_id==first);
    printf("Mapped virtual SDL gamepads: radial conditioning, identity, edge taps, neutral rearming, focus, selection and disconnect passed.\n");

    SDL_INIT_INTERFACE(&desc);
    desc.type=SDL_JOYSTICK_TYPE_UNKNOWN;desc.vendor_id=0x4321;desc.product_id=0x1234;
    desc.name="Henka unmapped virtual legacy controller";desc.naxes=6;desc.nbuttons=12;desc.nhats=1;
    raw_id=SDL_AttachVirtualJoystick(&desc);CHECK(raw_id!=0);
    raw=SDL_OpenJoystick(raw_id);CHECK(raw!=NULL);
    CHECK(!SDL_IsGamepad(raw_id));
    CHECK(henka_platform_controller_list(&pad,NULL,0,&count)==HENKA_SUCCESS&&count>=2);
    henka_raw_controller_info info={0};
    CHECK(henka_platform_controller_read(&pad,false,raw_id,&info,NULL,0,NULL,0,NULL,0)==HENKA_SUCCESS);
    CHECK(info.device_id==raw_id&&!info.mapped&&info.vendor_id==0x4321&&info.product_id==0x1234&&
        info.axis_count==6&&info.button_count==12&&info.hat_count==1&&info.guid[0]!=0&&info.guid[32]==0);
    int16_t axes[6]={99,99,99,99,99,99};uint8_t buttons[12]={99},hats[1]={99};
    CHECK(henka_platform_controller_read(&pad,false,raw_id,&info,axes,6,buttons,12,hats,1)==HENKA_ERROR_INVALID_STATE);
    CHECK(axes[0]==99&&buttons[0]==99&&hats[0]==99);
    CHECK(henka_platform_controller_read(&pad,true,raw_id,&info,axes,5,buttons,12,hats,1)==HENKA_ERROR_LIMIT);
    CHECK(axes[0]==99&&buttons[0]==99&&hats[0]==99);
    CHECK(SDL_SetJoystickVirtualAxis(raw,1,16384));
    CHECK(SDL_SetJoystickVirtualAxis(raw,0,8192));
    CHECK(SDL_SetJoystickVirtualAxis(raw,4,-16384));
    CHECK(SDL_SetJoystickVirtualButton(raw,8,true));
    CHECK(SDL_SetJoystickVirtualHat(raw,0,SDL_HAT_RIGHTUP));
    events(&pad,true);
    CHECK(henka_platform_controller_read(&pad,true,raw_id,&info,axes,6,buttons,12,hats,1)==HENKA_SUCCESS);
    CHECK(axes[1]==16384&&axes[0]==8192&&axes[4]==-16384&&buttons[8]==1&&hats[0]==SDL_HAT_RIGHTUP);
    henka_raw_controller_layout layout={0};layout.stick_axes[0]=1;layout.stick_axes[1]=0;
    layout.stick_axes[2]=4;layout.stick_axes[3]=3;layout.inverted_axis_mask=2U|4U;
    for(size_t i=0;i<HENKA_RAW_CONTROLLER_BUTTON_COUNT;++i)layout.buttons[i]=-1;
    layout.buttons[0]=8;layout.buttons[1]=2;layout.dpad_hat=0;
    henka_raw_controller_layout invalid=layout;invalid.stick_axes[2]=1;
    CHECK(henka_platform_controller_select_raw(&pad,raw_id,&invalid)==HENKA_ERROR_INVALID_ARGUMENT);
    henka_platform_gamepad_sample(&pad,true,&s);CHECK(s.device_id==first&&!s.raw_calibrated);
    invalid=layout;invalid.buttons[1]=8;
    CHECK(henka_platform_controller_select_raw(&pad,raw_id,&invalid)==HENKA_ERROR_INVALID_ARGUMENT);
    CHECK(henka_platform_controller_select_raw(&pad,raw_id,&layout)==HENKA_SUCCESS);
    henka_platform_gamepad_sample(&pad,true,&s);CHECK(s.device_id==raw_id&&s.raw_calibrated&&!s.admitted);
    for(int i=0;i<6;++i)CHECK(SDL_SetJoystickVirtualAxis(raw,i,0));
    CHECK(SDL_SetJoystickVirtualButton(raw,8,false));CHECK(SDL_SetJoystickVirtualHat(raw,0,SDL_HAT_CENTERED));
    events(&pad,true);henka_platform_gamepad_sample(&pad,true,&s);CHECK(s.raw_calibrated&&s.admitted);
    CHECK(SDL_SetJoystickVirtualAxis(raw,1,16384));CHECK(SDL_SetJoystickVirtualAxis(raw,0,8192));
    CHECK(SDL_SetJoystickVirtualAxis(raw,4,-16384));
    CHECK(SDL_SetJoystickVirtualButton(raw,8,true));CHECK(SDL_SetJoystickVirtualHat(raw,0,SDL_HAT_RIGHTUP));
    events(&pad,true);henka_platform_gamepad_sample(&pad,true,&s);
    CHECK(s.raw_move.x>.49f&&s.raw_move.y<-.24f&&s.raw_look.x>.49f&&
        (s.buttons_down&HENKA_GAMEPAD_SOUTH)!=0U&&(s.buttons_pressed&HENKA_GAMEPAD_DPAD_RIGHT)!=0U&&
        (s.buttons_pressed&HENKA_GAMEPAD_DPAD_UP)!=0U&&s.left_trigger==0&&s.right_trigger==0);
    CHECK(SDL_SetJoystickVirtualButton(raw,2,true));events(&pad,true);
    CHECK(SDL_SetJoystickVirtualButton(raw,2,false));events(&pad,true);
    henka_platform_gamepad_sample(&pad,true,&s);
    CHECK((s.buttons_pressed&HENKA_GAMEPAD_EAST)!=0U&&(s.buttons_released&HENKA_GAMEPAD_EAST)!=0U);
    henka_platform_gamepad_sample(&pad,false,&s);CHECK(!s.admitted&&s.move.x==0);
    henka_platform_gamepad_sample(&pad,true,&s);CHECK(!s.admitted);
    SDL_CloseJoystick(raw);raw=NULL;CHECK(SDL_DetachVirtualJoystick(raw_id));raw_id=0;events(&pad,true);
    henka_platform_gamepad_sample(&pad,true,&s);CHECK(!s.connected&&s.device_id==0);
    CHECK(henka_platform_gamepad_select(&pad,first)==HENKA_SUCCESS);
    henka_platform_gamepad_sample(&pad,true,&s);CHECK(s.connected&&s.admitted&&!s.raw_calibrated);
    printf("Unmapped virtual legacy controller: raw axes/buttons/hat diagnostics, explicit order/inversion, invalid mapping rollback, edge taps and rearm passed.\n");
    result=0;
done:
    if(a!=NULL)SDL_CloseJoystick(a);
    if(b!=NULL)SDL_CloseJoystick(b);
    if(raw!=NULL)SDL_CloseJoystick(raw);
    if(first!=0)SDL_DetachVirtualJoystick(first);
    if(second!=0)SDL_DetachVirtualJoystick(second);
    if(raw_id!=0)SDL_DetachVirtualJoystick(raw_id);
    henka_platform_gamepad_destroy(&pad);
    return result;
}
