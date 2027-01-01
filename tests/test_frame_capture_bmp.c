#include <assert.h>
#include <stdio.h>
#include <string.h>
#include "../engine/src/core/frame_capture_bmp.h"
#include "../engine/src/core/memory_internal.h"

int main(int argc, char** argv)
{
    const unsigned char rgba[16] = {255,0,0,255,0,255,0,255,0,0,255,255,255,255,255,255};
    const char expected[] = "ED56E13CE3FE59852C887451E75B7AA014622A1DC6E0FDE7BC6C8D3C5B4EB937";
    char digest[65] = "not valid";
    unsigned char original[70];
    unsigned char after[70];
    FILE* f = NULL;
    assert(argc == 2);
    henka_memory_test_fail_after(0U);
    const bool allocation_failed = !henka_frame_capture_bmp_publish(argv[1],2,2,rgba,true,digest);
    henka_memory_test_disable_failures();
    assert(allocation_failed && digest[0]=='\0');
    assert(henka_frame_capture_bmp_publish(argv[1],2,2,rgba,true,digest));
    assert(strcmp(digest,expected)==0);
#ifdef _WIN32
    assert(fopen_s(&f,argv[1],"rb")==0);
#else
    f=fopen(argv[1],"rb");
#endif
    assert(f && fread(original,1,sizeof(original),f)==sizeof(original) && fgetc(f)==EOF && fclose(f)==0);
    assert(!henka_frame_capture_bmp_publish(argv[1],2,2,rgba,true,digest));
    assert(digest[0]=='\0');
#ifdef _WIN32
    assert(fopen_s(&f,argv[1],"rb")==0);
#else
    f=fopen(argv[1],"rb");
#endif
    assert(f && fread(after,1,sizeof(after),f)==sizeof(after) && fgetc(f)==EOF && fclose(f)==0);
    assert(memcmp(original,after,sizeof(original))==0);
    assert(!henka_frame_capture_bmp_publish(argv[1],0,2,rgba,true,digest));
    assert(digest[0]=='\0');
    assert(remove(argv[1])==0);
    return 0;
}
