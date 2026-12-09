#include <henka/animation2d_asset.h>
#include <stdio.h>
#include <string.h>
#define CHECK(x) do { if (!(x)) { fprintf(stderr,"line %d: %s\n",__LINE__,#x); goto cleanup; } } while (0)
static FILE* test_open(const char* path,const char* mode)
{
#if defined(_WIN32)
    FILE* f=NULL;
    if (fopen_s(&f,path,mode)!=0) return NULL;
    return f;
#else
    return fopen(path,mode);
#endif
}
int main(void)
{
    const char* root=".",*path="animation2d-test.hag2",*temp="animation2d-test.hag2.hag2-tmp";
    henka_sprite2d_frame frame={1,1};
    const henka_animation2d_state_def state={1,&frame,1,HENKA_SPRITE2D_LOOP};
    const henka_animation2d_graph graph={&state,1,NULL,0};
    unsigned char bytes[64],saved[64];
    size_t n=0;
    henka_animation2d_asset_counts counts={0};
    FILE* file=NULL;
    bool own_path=false,own_temp=false;
    int result=1;
    file=test_open(path,"wbx"); CHECK(file); own_path=true;
    { const int status=fclose(file); file=NULL; CHECK(status==0); }
    CHECK(henka_animation2d_asset_save_file(&graph,root,path,bytes,sizeof(bytes))==HENKA_SUCCESS);
    CHECK(henka_animation2d_asset_read_file(root,path,bytes,sizeof(bytes),&n,&counts)==HENKA_SUCCESS);
    CHECK(n==52U && counts.states==1U && counts.frames==1U && counts.transitions==0U);
    memcpy(saved,bytes,n);
    file=test_open(temp,"wbx"); CHECK(file); own_temp=true; CHECK(fputc(73,file)==73);
    { const int status=fclose(file); file=NULL; CHECK(status==0); }
    frame.duration_ticks=2;
    CHECK(henka_animation2d_asset_save_file(&graph,root,path,bytes,sizeof(bytes))==HENKA_ERROR_PLATFORM);
    file=test_open(temp,"rb"); CHECK(file); CHECK(fgetc(file)==73 && fgetc(file)==EOF);
    { const int status=fclose(file); file=NULL; CHECK(status==0); }
    CHECK(henka_animation2d_asset_read_file(root,path,bytes,sizeof(bytes),&n,&counts)==HENKA_SUCCESS && memcmp(bytes,saved,n)==0);
    CHECK(henka_animation2d_asset_read_file(root,path,bytes,n-1U,&n,&counts)==HENKA_ERROR_LIMIT);
    CHECK(n==52U && counts.frames==1U);
    CHECK(henka_animation2d_asset_read_file(root,path,&n,sizeof(n),&n,&counts)==HENKA_ERROR_INVALID_ARGUMENT);
    CHECK(n==52U);
    CHECK(henka_animation2d_asset_save_file(&graph,root,"../escape.hag2",bytes,sizeof(bytes))!=HENKA_SUCCESS);
    file=test_open(path,"ab"); CHECK(file); CHECK(fputc(1,file)==1);
    { const int status=fclose(file); file=NULL; CHECK(status==0); }
    CHECK(henka_animation2d_asset_read_file(root,path,bytes,sizeof(bytes),&n,&counts)==HENKA_ERROR_ASSET_SOURCE);
    CHECK(n==52U && counts.frames==1U);
    puts("HAG2 file: real save/read, temp collision, bounded read, overlap, traversal and trailing data checks passed");
    result=0;
cleanup:
    if (file) (void)fclose(file);
    if (own_temp) (void)remove(temp);
    if (own_path) (void)remove(path);
    return result;
}
