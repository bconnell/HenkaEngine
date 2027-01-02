#include "editor_utility_settings_layout.h"
#include <stdio.h>

#define CHECK(x) do {if(!(x)){fprintf(stderr,"track layout line %d: %s\n",__LINE__,#x);return 1;}} while(0)
#define OK(x) CHECK((x)==HENKA_SUCCESS)
int main(void)
{
    for(size_t i=0;i<2U;++i)
    {
        sandbox3d_utility_settings_layout layout;
        const henka_ui_rect viewport={9.25f,40.0f,i?304.0f:112.0f,160.0f};
        OK(sandbox3d_utility_settings_layout_build_with_track(viewport,false,true,true,0.0f,&layout));
        CHECK(layout.weather_track_toggle.y>layout.weather_precision_cancel.y);
        for(size_t j=0;j<16U;++j)
        {
            const henka_ui_rect row=layout.weather_track_rows[j];
            CHECK(row.width==viewport.width&&row.height==24.0f);
            CHECK(row.y>=layout.weather_track_toggle.y+layout.weather_track_toggle.height);
            if(j) CHECK(row.y>=layout.weather_track_rows[j-1U].y+24.0f);
        }
        CHECK(layout.weather_track_rows[15].y+24.0f<layout.compass_heading.y);
    }
    puts("Native HWTK editor narrow/wide timeline layout PASS");
    return 0;
}
