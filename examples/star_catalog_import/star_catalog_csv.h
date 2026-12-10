#ifndef HENKA_STAR_CATALOG_IMPORT_CSV_H
#define HENKA_STAR_CATALOG_IMPORT_CSV_H
#include <henka/star_catalog.h>
#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <math.h>
#include <errno.h>
#define STAR_CSV_LINE_MAX 256U

/* Tool-only reader. The calling process must use the C numeric locale.
 * Candidate records may change on failure; publish only on SUCCESS. */
static inline henka_result csv_line(FILE* file,char* line,bool* present)
{
    size_t n=0;
    int ch;
    *present=false;
    while ((ch=fgetc(file))!=EOF)
    {
        *present=true;
        if (ch=='\n') break;
        if (ch=='\r')
        {
            ch=fgetc(file);
            if (ch!='\n' && ch!=EOF) return HENKA_ERROR_ASSET_SOURCE;
            break;
        }
        if (!ch || n==STAR_CSV_LINE_MAX) return HENKA_ERROR_ASSET_SOURCE;
        line[n++]=(char)ch;
    }
    if (ferror(file)) return HENKA_ERROR_PLATFORM;
    line[n]='\0';return HENKA_SUCCESS;
}
static inline char* csv_trim(char* s)
{
    while (*s==' ' || *s=='\t') ++s;
    size_t n=strlen(s);
    while (n && (s[n-1U]==' ' || s[n-1U]=='\t')) s[--n]='\0';
    return s;
}
static inline bool csv_digit(char c) {return c>='0' && c<='9';}
static inline bool csv_id(const char* s,uint64_t* out)
{
    uint64_t n=0;
    if (!*s) return false;
    for (;*s;++s)
    {
        if (!csv_digit(*s)) return false;
        const uint64_t d=(uint64_t)(*s-'0');
        if (n>(UINT64_MAX-d)/10U) return false;
        n=n*10U+d;
    }
    if (!n) return false;
    *out=n;return true;
}
static inline bool csv_number(const char* s,double* out)
{
    /* Require decimal syntax, rejecting hex, NaN, infinity and locale forms. */
    const char* p=s;
    if (*p=='+' || *p=='-') ++p;
    bool digits=false;
    while (csv_digit(*p)) {digits=true;++p;}
    if (*p=='.') {++p;while (csv_digit(*p)) {digits=true;++p;}}
    if (!digits) return false;
    if (*p=='e' || *p=='E')
    {
        ++p;if (*p=='+' || *p=='-') ++p;
        if (!csv_digit(*p)) return false;
        while (csv_digit(*p)) ++p;
    }
    if (*p) return false;
    char* end=NULL;
    errno=0;
    const double value=strtod(s,&end);
    if (errno==ERANGE || end!=p || !isfinite(value)) return false;
    *out=value;return true;
}
static inline bool csv_entry(char* line,henka_star_catalog_entry* out)
{
    char* fields[4];
    char* p=line;
    for (size_t i=0;i<3;++i)
    {
        char* comma=strchr(p,',');
        if (!comma) return false;
        *comma='\0';fields[i]=csv_trim(p);p=comma+1;
    }
    if (strchr(p,',')) return false;
    fields[3]=csv_trim(p);
    henka_star_catalog_entry e={0};double m;
    if (!csv_id(fields[0],&e.id) || !csv_number(fields[1],&e.right_ascension_degrees) ||
        !csv_number(fields[2],&e.declination_degrees) || !csv_number(fields[3],&m) ||
        e.right_ascension_degrees<0 || e.right_ascension_degrees>360 ||
        e.declination_degrees<-90 || e.declination_degrees>90 || m<-30 || m>30) return false;
    e.magnitude=(float)m;*out=e;return true;
}
static inline int csv_compare(const void* a,const void* b)
{
    const uint64_t x=((const henka_star_catalog_entry*)a)->id,y=((const henka_star_catalog_entry*)b)->id;
    return x<y?-1:x>y?1:0;
}
static inline henka_result csv_read_catalog(FILE* file,henka_star_catalog_entry* entries,
    size_t capacity,size_t* out_count,size_t* error_line)
{
    if (!file || !entries || !capacity || capacity>HENKA_STAR_CATALOG_MAX_ENTRIES || !out_count || !error_line)
        return HENKA_ERROR_INVALID_ARGUMENT;
    char line[STAR_CSV_LINE_MAX+1U];bool present;
    size_t count=0,number=1;
    *error_line=number;
    henka_result r=csv_line(file,line,&present);
    if (r!=HENKA_SUCCESS) return r;
    const char* header=line;
    if (strncmp(header,"\xef\xbb\xbf",3U)==0) header+=3;
    if (!present || strcmp(header,"id,ra_degrees,dec_degrees,magnitude")!=0) return HENKA_ERROR_ASSET_SOURCE;
    for (;;)
    {
        ++number;*error_line=number;
        r=csv_line(file,line,&present);
        if (r!=HENKA_SUCCESS) return r;
        if (!present) break;
        if (count==capacity) return HENKA_ERROR_LIMIT;
        if (!csv_entry(line,&entries[count])) return HENKA_ERROR_ASSET_SOURCE;
        ++count;
    }
    qsort(entries,count,sizeof(*entries),csv_compare);
    for (size_t i=1;i<count;++i)
        if (entries[i-1U].id==entries[i].id) {*error_line=0;return HENKA_ERROR_ASSET_SOURCE;}
    *out_count=count;*error_line=0;return HENKA_SUCCESS;
}
#endif
