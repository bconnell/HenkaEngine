#include <henka/persistence.h>
#include <stdbool.h>
#include <stdio.h>
#define CHECK(x) do {if (!(x)) {fprintf(stderr,"line %d: %s\n",__LINE__,#x);goto cleanup;}} while (0)
static FILE* test_open(const char* p,const char* mode)
{
#if defined(_WIN32)
    FILE* f=NULL;
    if (fopen_s(&f,p,mode)!=0) return NULL;
    return f;
#else
    return fopen(p,mode);
#endif
}
int main(void)
{
    const char* prepared="publish-new-prepared.regression",*dest="publish-new-destination.regression",*other="publish-new-other.regression";
    FILE* f=NULL;bool own_prepared=false,own_dest=false,own_other=false;int rc=1;
    f=test_open(prepared,"wbx");CHECK(f);own_prepared=true;CHECK(fputc(73,f)==73);
    {int s=fclose(f);f=NULL;CHECK(s==0);}
    f=test_open(other,"wbx");CHECK(f);own_other=true;CHECK(fputc(42,f)==42);
    {int s=fclose(f);f=NULL;CHECK(s==0);}
    /* Own and remove a destination reservation so we never assume a name is
     * free or delete a pre-existing fixture owned by another invocation. */
    f=test_open(dest,"wbx");CHECK(f);own_dest=true;{int s=fclose(f);f=NULL;CHECK(s==0);}
    CHECK(remove(dest)==0);own_dest=false;
    CHECK(henka_file_publish_new(prepared,dest)==HENKA_SUCCESS);own_dest=true;
    CHECK(henka_file_publish_new(other,dest)==HENKA_ERROR_PLATFORM);
    CHECK(henka_file_publish_new(NULL,dest)==HENKA_ERROR_INVALID_ARGUMENT);
    CHECK(henka_file_publish_new(prepared,"")==HENKA_ERROR_INVALID_ARGUMENT);
    f=test_open(prepared,"rb");CHECK(f && fgetc(f)==73 && fgetc(f)==EOF);{int s=fclose(f);f=NULL;CHECK(s==0);}
    CHECK(remove(prepared)==0);own_prepared=false;
    f=test_open(dest,"rb");CHECK(f && fgetc(f)==73 && fgetc(f)==EOF);{int s=fclose(f);f=NULL;CHECK(s==0);}
    f=test_open(other,"rb");CHECK(f && fgetc(f)==42 && fgetc(f)==EOF);{int s=fclose(f);f=NULL;CHECK(s==0);}
    CHECK(henka_file_publish_new(prepared,dest)==HENKA_ERROR_PLATFORM);
    puts("Atomic create-only publication and prepared-file ownership passed");rc=0;
cleanup:
    if (f) (void)fclose(f);
    if (own_prepared) (void)remove(prepared);
    if (own_dest) (void)remove(dest);
    if (own_other) (void)remove(other);
    return rc;
}
