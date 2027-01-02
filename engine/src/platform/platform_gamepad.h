#ifndef HENKA_PLATFORM_GAMEPAD_H
#define HENKA_PLATFORM_GAMEPAD_H
#include <henka/input.h>
#include <SDL3/SDL.h>

typedef struct henka_platform_gamepad
{
    SDL_Gamepad* handle;
    SDL_Joystick* raw_handle;
    henka_raw_controller_layout raw_layout;
    uint32_t raw_hat_down;
    bool available;
    bool automatic;
    bool rescan;
    bool armed;
    uint32_t previous_down;
    uint32_t event_pressed,event_released;
} henka_platform_gamepad;

void henka_platform_gamepad_initialize(henka_platform_gamepad* gamepad);
void henka_platform_gamepad_destroy(henka_platform_gamepad* gamepad);
void henka_platform_gamepad_disarm(henka_platform_gamepad* gamepad);
void henka_platform_gamepad_event(henka_platform_gamepad* gamepad,const SDL_Event* event,bool admitted);
void henka_platform_gamepad_sample(henka_platform_gamepad* gamepad,bool admitted,henka_gamepad_snapshot* out);
henka_result henka_platform_gamepad_list(const henka_platform_gamepad* gamepad,uint32_t* ids,size_t capacity,size_t* out_count);
henka_result henka_platform_gamepad_select(henka_platform_gamepad* gamepad,uint32_t id);
henka_result henka_platform_controller_list(const henka_platform_gamepad* gamepad,uint32_t* ids,size_t capacity,size_t* out_count);
henka_result henka_platform_controller_read(const henka_platform_gamepad* gamepad,bool admitted,
    uint32_t id,henka_raw_controller_info* info,int16_t* axes,size_t axis_capacity,
    uint8_t* buttons,size_t button_capacity,uint8_t* hats,size_t hat_capacity);
henka_result henka_platform_controller_select_raw(henka_platform_gamepad* gamepad,
    uint32_t id,const henka_raw_controller_layout* layout);


#endif
