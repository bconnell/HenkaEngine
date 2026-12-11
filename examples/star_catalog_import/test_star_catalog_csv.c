#include "star_catalog_csv.h"
#include <henka/star_catalog_asset.h>
#include <locale.h>
#define CHECK(x) do {if (!(x)) {fprintf(stderr,"line %d: %s\n",__LINE__,#x);return 1;}} while (0)
static henka_result parse(const char* bytes,size_t n,henka_star_catalog_entry* entries,size_t capacity,
    size_t* count,size_t* line)
{
    FILE* f=NULL;
#if defined(_WIN32)
    if (tmpfile_s(&f)!=0) return HENKA_ERROR_PLATFORM;
#else
    f=tmpfile();
#endif
    if (!f) return HENKA_ERROR_PLATFORM;
    if (fwrite(bytes,1U,n,f)!=n || fseek(f,0,SEEK_SET)!=0) {(void)fclose(f);return HENKA_ERROR_PLATFORM;}
    henka_result r=csv_read_catalog(f,entries,capacity,count,line);
    if (fclose(f)!=0) r=HENKA_ERROR_PLATFORM;
    return r;
}
#define HEADER "id,ra_degrees,dec_degrees,magnitude\n"
int main(void)
{
    CHECK(setlocale(LC_NUMERIC,"C")!=NULL);
    const char valid[]="\xef\xbb\xbf" "id,ra_degrees,dec_degrees,magnitude\r\n18446744073709551615,360,90,30\r\n2, 1.25e2 , -2.5 , +.5\r\n1,0,-90,-30";
    henka_star_catalog_entry entries[3],decoded[3];
    henka_star_catalog_sample samples[3];
    unsigned char wire[100];
    size_t count=99,line=99,size=0;
    CHECK(parse(valid,sizeof(valid)-1U,entries,3,&count,&line)==HENKA_SUCCESS && count==3 && line==0);
    CHECK(entries[0].id==1 && entries[1].id==2 && entries[2].id==UINT64_MAX);
    CHECK(entries[1].right_ascension_degrees==125 && entries[1].declination_degrees==-2.5 && entries[1].magnitude==0.5f);
    CHECK(henka_star_catalog_asset_encode(entries,count,wire,sizeof(wire),&size)==HENKA_SUCCESS && size==100);
    CHECK(henka_star_catalog_asset_decode(wire,size,decoded,3,&count)==HENKA_SUCCESS && count==3);
    CHECK(henka_star_catalog_project(2451545,2451545,0,0,decoded,count,-1,30,samples,3,&count)==HENKA_SUCCESS && count==3);
    CHECK(samples[0].id==1 && samples[2].id==UINT64_MAX);
    count=99;
    CHECK(parse(valid,sizeof(valid)-1U,entries,2,&count,&line)==HENKA_ERROR_LIMIT && count==99 && line==4);
    const char* invalid[]={HEADER "0,0,0,0",HEADER "18446744073709551616,0,0,0",HEADER "1,361,0,0",
        HEADER "1,0,-91,0",HEADER "1,0,0,31",HEADER "1,NaN,0,0",HEADER "1,0x1p0,0,0",
        HEADER "1,1e999,0,0",HEADER "1,1e,0,0",HEADER "1,.,0,0",HEADER "1,0,0,0,5",
        HEADER "1,0,0",HEADER "\n",HEADER "1,0,0,0\r2,0,0,0",HEADER "1,0,0,0\n1,2,3,4", "wrong\n1,0,0,0"};
    for (size_t i=0;i<sizeof(invalid)/sizeof(invalid[0]);++i)
        CHECK(parse(invalid[i],strlen(invalid[i]),entries,3,&count,&line)==HENKA_ERROR_ASSET_SOURCE && count==99);
    const char nul[]=HEADER "1,0,0,0\0extra\n";
    CHECK(parse(nul,sizeof(nul)-1U,entries,3,&count,&line)==HENKA_ERROR_ASSET_SOURCE && count==99);
    char long_line[sizeof(HEADER)+STAR_CSV_LINE_MAX+3U];
    memcpy(long_line,HEADER,sizeof(HEADER)-1U);memset(long_line+sizeof(HEADER)-1U,'1',STAR_CSV_LINE_MAX+4U);
    CHECK(parse(long_line,sizeof(long_line),entries,3,&count,&line)==HENKA_ERROR_ASSET_SOURCE && count==99);
    CHECK(parse(HEADER,strlen(HEADER),entries,3,&count,&line)==HENKA_SUCCESS && count==0);
    puts("CSV import: sorted IDs, BOM/CRLF, decimal syntax, rejection and CSV-HSTR-projection integration passed");
    return 0;
}
