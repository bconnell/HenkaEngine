#include <henka/star_catalog_asset.h>
#include <henka/persistence.h>
#include <henka/memory.h>
#include <locale.h>
#include "star_catalog_csv.h"

static FILE* open_input(const char* path)
{
#if defined(_WIN32)
    FILE* f=NULL;
    if (fopen_s(&f,path,"rb")!=0) return NULL;
    return f;
#else
    return fopen(path,"rb");
#endif
}
static char ascii_lower(char c) {return c>='A' && c<='Z'?(char)(c+('a'-'A')):c;}
static bool extension(const char* path,const char* suffix)
{
    const size_t n=strlen(path),m=strlen(suffix);
    if (n<=m) return false;
    for (size_t i=0;i<m;++i) if (ascii_lower(path[n-m+i])!=suffix[i]) return false;
    return true;
}
int main(int argc,char** argv)
{
    if ((argc!=4 && argc!=5) || !argv[1][0] || !extension(argv[2],".csv") ||
        !extension(argv[3],".hstr") || (argc==5 && strcmp(argv[4],"--replace")!=0))
    {
        fputs("Usage: henka_star_catalog_import <project-root> <source.csv> <destination.hstr> [--replace]\n",stderr);
        return 2;
    }
    if (!setlocale(LC_NUMERIC,"C")) return 1;
    char* path=NULL;
    FILE* file=NULL;
    henka_star_catalog_entry* entries=NULL;
    void* scratch=NULL;
    size_t count=0,line=0,size=0;
    henka_result r=henka_path_resolve_confined_file(argv[1],argv[2],false,&path);
    if (r!=HENKA_SUCCESS) goto cleanup;
    file=open_input(path);
    if (!file) {r=HENKA_ERROR_PLATFORM;goto cleanup;}
    entries=henka_malloc(HENKA_STAR_CATALOG_MAX_ENTRIES*sizeof(*entries));
    if (!entries) {r=HENKA_ERROR_OUT_OF_MEMORY;goto cleanup;}
    r=csv_read_catalog(file,entries,HENKA_STAR_CATALOG_MAX_ENTRIES,&count,&line);
    if (fclose(file)!=0 && r==HENKA_SUCCESS) r=HENKA_ERROR_PLATFORM;
    file=NULL;
    if (r!=HENKA_SUCCESS) goto cleanup;
    r=henka_star_catalog_asset_encode(entries,count,NULL,0,&size);
    if (r!=HENKA_SUCCESS) goto cleanup;
    scratch=henka_malloc(size);
    if (!scratch) {r=HENKA_ERROR_OUT_OF_MEMORY;goto cleanup;}
    r=argc==5?henka_star_catalog_asset_save(entries,count,argv[1],argv[3],scratch,size):
        henka_star_catalog_asset_create(entries,count,argv[1],argv[3],scratch,size);
    if (r==HENKA_SUCCESS) printf("Imported %zu J2000 entries into %s\n",count,argv[3]);
cleanup:
    if (file) (void)fclose(file);
    henka_free(scratch);henka_free(entries);henka_free(path);
    if (r!=HENKA_SUCCESS)
    {
        if (line) fprintf(stderr,"Catalog rejected at line %zu: %s\n",line,henka_result_to_string(r));
        else fprintf(stderr,"Catalog import failed: %s\n",henka_result_to_string(r));
    }
    return r==HENKA_SUCCESS?0:1;
}
