#include "../examples/weather_workbench/celestial_fields.h"

#define CHECK(x) do { if (!(x)) { fprintf(stderr,"celestial fields line %d: %s\n",__LINE__,#x); return 1; } } while (0)

int main(void)
{
    celestial_fields fields, prior;
    henka_celestial_clock c={2451545.0,40.5,-90.25,3.0f,0.2f,-86400}, result;
    for (int i=0;i<2000;++i)
    {
        c.latitude_degrees=(double)i*0.09-90.0;
        c.longitude_degrees=(double)i*0.18-180.0;
        c.offset_seconds=(int64_t)i*86400-86400000;
        celestial_fields_format(&fields,&c);
        CHECK(celestial_fields_parse(&fields,&result)==HENKA_SUCCESS);
        CHECK(c.epoch_julian_date==result.epoch_julian_date && c.latitude_degrees==result.latitude_degrees &&
            c.longitude_degrees==result.longitude_degrees && c.peak_sun_intensity==result.peak_sun_intensity &&
            c.full_moon_intensity==result.full_moon_intensity && c.offset_seconds==result.offset_seconds);
    }
    prior=fields;
    const char* invalid[]={"", "nan", "inf", "0x1p2", "12x", " 3", "1e999", "--2", "1.2.3"};
    for (size_t i=0;i<sizeof(invalid)/sizeof(invalid[0]);++i)
    {
        fields=prior;
        (void)snprintf(fields.value[1],CELESTIAL_FIELD_CAPACITY,"%s",invalid[i]);
        CHECK(celestial_fields_parse(&fields,&result)==HENKA_ERROR_INVALID_ARGUMENT);
        CHECK(result.latitude_degrees==c.latitude_degrees && result.offset_seconds==c.offset_seconds);
    }
    fields=prior; memset(fields.value[0],'1',CELESTIAL_FIELD_CAPACITY);
    CHECK(celestial_fields_parse(&fields,&result)==HENKA_ERROR_INVALID_ARGUMENT);
    fields=prior; (void)snprintf(fields.value[5],CELESTIAL_FIELD_CAPACITY,"9223372036854775808");
    CHECK(celestial_fields_parse(&fields,&result)==HENKA_ERROR_INVALID_ARGUMENT);
    fields=prior; (void)snprintf(fields.value[3],CELESTIAL_FIELD_CAPACITY,"64.00000001");
    CHECK(celestial_fields_parse(&fields,&result)==HENKA_ERROR_INVALID_ARGUMENT);
    puts("celestial fields: 2000 exact format/parse round trips and malformed input checks passed");
    return 0;
}
