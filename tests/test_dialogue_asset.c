#if !defined(_WIN32) && !defined(_POSIX_C_SOURCE)
#define _POSIX_C_SOURCE 200809L
#endif
#include <assert.h>
#include <stdbool.h>
#include <errno.h>
#include <stdio.h>
#include <string.h>
#include <stdlib.h>
#include <time.h>
#include <henka/dialogue_asset.h>
#include <henka/memory.h>
#include "../engine/src/core/memory_internal.h"
#ifdef _WIN32
#include <direct.h>
#include <windows.h>
#else
#include <sys/stat.h>
#include <unistd.h>
#endif

static const henka_dialogue_choice a_choices[]={{UINT64_MAX,"Again",UINT64_C(0x123456789abcdef0)}};
static const henka_dialogue_choice b_choices[]={{100U,"Ask",37U},{88U,"Close",0U}};
static const henka_dialogue_node nodes[]={
    {37U,"Guide \xe2\x98\x83","\t Leading\nSecond line \r\n trailing ",a_choices,1U},
    {UINT64_C(0x123456789abcdef0),"","Question",b_choices,2U}};
static const henka_dialogue_graph graph={UINT64_MAX,UINT64_C(0x123456789abcdef0),nodes,2U};
static FILE* open_file(const char* path,const char* mode)
{
    FILE* file=NULL;
#ifdef _MSC_VER
    if (fopen_s(&file,path,mode)!=0) return NULL;
#else
    file=fopen(path,mode);
#endif
    return file;
}
static size_t read_bytes(const char* path,unsigned char* bytes,size_t capacity)
{
    FILE* file=open_file(path,"rb");assert(file);
    const size_t size=fread(bytes,1U,capacity,file);
    assert(size<capacity && feof(file) && !ferror(file));
    assert(fclose(file)==0);
    return size;
}
static void write_bytes(const char* path,const unsigned char* bytes,size_t size)
{
    FILE* file=open_file(path,"wb");assert(file);
    assert(fwrite(bytes,1U,size,file)==size && fclose(file)==0);
}
static void set_u64(unsigned char* bytes,uint64_t value)
{
    for (size_t i=0U;i<8U;++i) bytes[i]=(unsigned char)(value>>(8U*i));
}
static void check_graph(const henka_dialogue_graph* loaded,const henka_dialogue_graph* source)
{
    assert(loaded && loaded->id==source->id && loaded->entry_node==source->entry_node && loaded->node_count==source->node_count);
    for(size_t i=0;i<source->node_count;++i)
    {
        const henka_dialogue_node *a=&loaded->nodes[i],*b=&source->nodes[i];
        assert(a->id==b->id && !strcmp(a->speaker,b->speaker) && !strcmp(a->text,b->text) && a->choice_count==b->choice_count);
        for(size_t j=0;j<b->choice_count;++j)
            assert(a->choices[j].id==b->choices[j].id && a->choices[j].target_node==b->choices[j].target_node &&
                !strcmp(a->choices[j].label,b->choices[j].label));
    }
}
static void expect_invalid(const char* root,const char* relative)
{
    const size_t before=henka_memory_get_allocation_count();
    henka_dialogue_asset* asset=NULL;
    assert(henka_dialogue_asset_load_file(root,relative,&asset)!=HENKA_SUCCESS);
    assert(!asset && henka_memory_get_allocation_count()==before);
}
static void test_round_trip(const char* root,const char* path,const char* copy)
{
    unsigned char original[4096],observed[4096];
    assert(henka_dialogue_asset_save_file(&graph,root,"authored.hdlg")==HENKA_SUCCESS);
    const size_t size=read_bytes(path,original,sizeof(original));
    henka_dialogue_asset* asset=NULL;
    assert(henka_dialogue_asset_load_file(root,"authored.hdlg",&asset)==HENKA_SUCCESS);
    const henka_dialogue_graph* loaded=henka_dialogue_asset_get_graph(asset);
    check_graph(loaded,&graph);
    assert(henka_dialogue_asset_save_file(loaded,root,"copy.hdlg")==HENKA_SUCCESS);
    assert(read_bytes(copy,observed,sizeof(observed))==size && memcmp(original,observed,size)==0);
    assert(henka_dialogue_asset_load_file(root,"copy.hdlg",&asset)==HENKA_ERROR_INVALID_ARGUMENT && henka_dialogue_asset_get_graph(asset)==loaded);
    henka_dialogue* runtime=NULL;
    assert(henka_dialogue_create(loaded,&runtime)==HENKA_SUCCESS);
    henka_dialogue_asset_destroy(asset);
    henka_dialogue_event event;
    assert(henka_dialogue_start(runtime,&event)==HENKA_SUCCESS && event.to_node==graph.entry_node);
    assert(henka_dialogue_choose(runtime,event.revision,100U,&event)==HENKA_SUCCESS && event.to_node==37U);
    assert(henka_dialogue_choose(runtime,event.revision,UINT64_MAX,&event)==HENKA_SUCCESS && event.to_node==graph.entry_node);
    assert(henka_dialogue_choose(runtime,event.revision,88U,&event)==HENKA_SUCCESS && event.kind==HENKA_DIALOGUE_EVENT_ENDED);
    henka_dialogue_destroy(runtime);
    assert(read_bytes(path,observed,sizeof(observed))==size && memcmp(original,observed,size)==0);
}
static void test_malformed(const char* root,const char* path,const char* copy)
{
    unsigned char original[4096],mutated[4096];
    const size_t size=read_bytes(path,original,sizeof(original));
    /* Every strict prefix is incomplete, including mid-string/mid-ID. */
    for(size_t n=0U;n<size;++n) {write_bytes(copy,original,n);expect_invalid(root,"copy.hdlg");}
    memcpy(mutated,original,size);mutated[0]='X';write_bytes(copy,mutated,size);expect_invalid(root,"copy.hdlg");
    memcpy(mutated,original,size);set_u64(mutated+4,2U);write_bytes(copy,mutated,size);expect_invalid(root,"copy.hdlg");
    memcpy(mutated,original,size);set_u64(mutated+28,UINT64_MAX);write_bytes(copy,mutated,size);expect_invalid(root,"copy.hdlg");
    memcpy(mutated,original,size);set_u64(mutated+44,UINT64_MAX);write_bytes(copy,mutated,size);expect_invalid(root,"copy.hdlg");
    /* Huge but representable declarations must not cause giant allocations
     * from a tiny source; force any allocation >64 KiB to fail, then require
     * structural rejection rather than allocator exhaustion. */
    for (size_t field=0U;field<2U;++field)
    {
        memcpy(mutated,original,size);
        set_u64(mutated+(field?44U:28U),UINT64_C(1000000));
        write_bytes(copy,mutated,size);
        henka_dialogue_asset* bounded=NULL;
        const size_t before=henka_memory_get_allocation_count();
        henka_memory_test_fail_larger_than(65536U);
        const henka_result result=henka_dialogue_asset_load_file(root,"copy.hdlg",&bounded);
        henka_memory_test_disable_failures();
        assert(result==HENKA_ERROR_ASSET_SOURCE && !bounded && henka_memory_get_allocation_count()==before);
    }
    memcpy(mutated,original,size);mutated[52]=0U;write_bytes(copy,mutated,size);expect_invalid(root,"copy.hdlg");
    memcpy(mutated,original,size);mutated[52]=0xffU;write_bytes(copy,mutated,size);expect_invalid(root,"copy.hdlg");
    memcpy(mutated,original,size);mutated[size]=0;write_bytes(copy,mutated,size+1U);expect_invalid(root,"copy.hdlg");
    const size_t first_node_bytes=8U+8U+strlen(nodes[0].speaker)+8U+strlen(nodes[0].text)+8U+
        8U+8U+8U+strlen(a_choices[0].label);
    memcpy(mutated,original,size);set_u64(mutated+36U+first_node_bytes,37U);write_bytes(copy,mutated,size);expect_invalid(root,"copy.hdlg");
    const size_t first_target=36U+8U+8U+strlen(nodes[0].speaker)+8U+strlen(nodes[0].text)+8U+8U;
    memcpy(mutated,original,size);set_u64(mutated+first_target,999U);write_bytes(copy,mutated,size);expect_invalid(root,"copy.hdlg");
    const size_t second_choice=36U+first_node_bytes+8U+8U+strlen(nodes[1].speaker)+8U+strlen(nodes[1].text)+8U;
    memcpy(mutated,original,size);set_u64(mutated+second_choice,UINT64_MAX);write_bytes(copy,mutated,size);expect_invalid(root,"copy.hdlg");
}
static void test_faults_and_paths(const char* root,const char* path)
{
    unsigned char original[4096],observed[4096];
    const size_t size=read_bytes(path,original,sizeof(original));
    const size_t before=henka_memory_get_allocation_count();
    henka_dialogue_graph invalid=graph;
    invalid.entry_node=99U;
    assert(henka_dialogue_asset_save_file(&invalid,root,"authored.hdlg")!=HENKA_SUCCESS);
    assert(read_bytes(path,observed,sizeof(observed))==size && memcmp(original,observed,size)==0);
    assert(henka_dialogue_asset_save_file(&graph,root,"../outside.hdlg")!=HENKA_SUCCESS);
    assert(henka_dialogue_asset_save_file(&graph,root,"/outside.hdlg")!=HENKA_SUCCESS);
    expect_invalid(root,"../outside.hdlg");
    expect_invalid(root,"/outside.hdlg");
    bool success=false;
    for(size_t i=0U;i<256U;++i)
    {
        henka_dialogue_asset* asset=NULL;
        henka_memory_test_fail_after(i);
        const henka_result r=henka_dialogue_asset_load_file(root,"authored.hdlg",&asset);
        henka_memory_test_disable_failures();
        if(r==HENKA_SUCCESS){henka_dialogue_asset_destroy(asset);success=true;break;}
        assert(!asset && henka_memory_get_allocation_count()==before);
    }
    assert(success);
    henka_dialogue_graph revised=graph;revised.id=95U;
    success=false;
    for(size_t i=0U;i<256U;++i)
    {
        henka_memory_test_fail_after(i);
        const henka_result r=henka_dialogue_asset_save_file(&revised,root,"authored.hdlg");
        henka_memory_test_disable_failures();
        if(r==HENKA_SUCCESS){success=true;break;}
        assert(read_bytes(path,observed,sizeof(observed))==size && memcmp(original,observed,size)==0);
        assert(henka_memory_get_allocation_count()==before);
    }
    assert(success);
    assert(henka_memory_get_allocation_count()==before);
    henka_dialogue_asset* asset=NULL;
    assert(henka_dialogue_asset_load_file(root,"authored.hdlg",&asset)==HENKA_SUCCESS);
    check_graph(henka_dialogue_asset_get_graph(asset),&revised);
    henka_dialogue_asset_destroy(asset);
#ifndef _WIN32
    char link[512];(void)snprintf(link,sizeof(link),"%s/link.hdlg",root);
    assert(symlink("authored.hdlg",link)==0);
    expect_invalid(root,"link.hdlg");
    assert(henka_dialogue_asset_save_file(&graph,root,"link.hdlg")!=HENKA_SUCCESS);
    assert(unlink(link)==0);
    assert(symlink(".",link)==0);
    expect_invalid(root,"link.hdlg/authored.hdlg");
    assert(henka_dialogue_asset_save_file(&graph,root,"link.hdlg/authored.hdlg")!=HENKA_SUCCESS);
    assert(unlink(link)==0);
#endif
    assert(henka_dialogue_asset_save_file(&graph,root,"authored.hdlg")==HENKA_SUCCESS);
    assert(read_bytes(path,observed,sizeof(observed))==size && memcmp(original,observed,size)==0);
#ifdef _WIN32
    /* Real replacement failure: keep the old file open without delete
     * sharing. The writer may stage bytes but cannot publish over it. */
    HANDLE locked=CreateFileA(path,GENERIC_READ,FILE_SHARE_READ,NULL,OPEN_EXISTING,FILE_ATTRIBUTE_NORMAL,NULL);
    assert(locked!=INVALID_HANDLE_VALUE);
    const henka_result lock_result=henka_dialogue_asset_save_file(&revised,root,"authored.hdlg");
    assert(CloseHandle(locked));
    assert(lock_result!=HENKA_SUCCESS);
    assert(read_bytes(path,observed,sizeof(observed))==size && memcmp(original,observed,size)==0);
#else
    /* Real open/staging failure on the test-owned directory. Root can
     * bypass Unix permissions, so only assert the permission gate for
     * the ordinary unprivileged execution case. */
    if (geteuid()!=0U)
    {
        assert(chmod(root,0500)==0);
        const henka_result denied=henka_dialogue_asset_save_file(&revised,root,"authored.hdlg");
        assert(chmod(root,0700)==0);
        assert(denied!=HENKA_SUCCESS);
        assert(read_bytes(path,observed,sizeof(observed))==size && memcmp(original,observed,size)==0);
    }
#endif
}
static void test_large_graph(const char* root)
{
    const size_t count=4096U;
    henka_dialogue_node* node=calloc(count,sizeof(*node));
    henka_dialogue_choice* choice=calloc(count,sizeof(*choice));
    assert(node && choice);
    for(size_t i=0U;i<count;++i)
    {
        const uint64_t id=(uint64_t)(count-i);
        choice[i]=(henka_dialogue_choice){id,"Continue",id-1U};
        node[i]=(henka_dialogue_node){id,"","Text",&choice[i],1U};
    }
    const henka_dialogue_graph large={22U,(uint64_t)count,node,count};
    assert(henka_dialogue_asset_save_file(&large,root,"copy.hdlg")==HENKA_SUCCESS);
    henka_dialogue_asset* asset=NULL;
    assert(henka_dialogue_asset_load_file(root,"copy.hdlg",&asset)==HENKA_SUCCESS);
    check_graph(henka_dialogue_asset_get_graph(asset),&large);
    henka_dialogue_asset_destroy(asset);free(choice);free(node);
}

static void test_large_text(const char* root)
{
    char* text=malloc(20001U);assert(text);
    memset(text,'x',20000U);text[111]='\n';text[20000]='\0';
    henka_dialogue_node node={5U,"",text,&b_choices[1],1U};
    henka_dialogue_graph large={7U,5U,&node,1U};
    assert(henka_dialogue_asset_save_file(&large,root,"copy.hdlg")==HENKA_SUCCESS);
    henka_dialogue_asset* asset=NULL;
    assert(henka_dialogue_asset_load_file(root,"copy.hdlg",&asset)==HENKA_SUCCESS);
    check_graph(henka_dialogue_asset_get_graph(asset),&large);
    henka_dialogue_asset_destroy(asset);free(text);
}

int main(void)
{
    const size_t before=henka_memory_get_allocation_count();
    char root[256],path[512],copy[512];
    for(unsigned i=0U;;++i)
    {
        const int n=snprintf(root,sizeof(root),"dialogue-asset-%llu-%u",(unsigned long long)time(NULL),i);
        assert(n>0 && (size_t)n<sizeof(root));
#ifdef _WIN32
        const int result=_mkdir(root);
#else
        const int result=mkdir(root,0700);
#endif
        if(!result) break;
        assert(errno==EEXIST && i<1000U);
    }
    (void)snprintf(path,sizeof(path),"%s/authored.hdlg",root);
    (void)snprintf(copy,sizeof(copy),"%s/copy.hdlg",root);
    test_round_trip(root,path,copy);
    test_malformed(root,path,copy);
    test_faults_and_paths(root,path);
    test_large_text(root);
    test_large_graph(root);
    assert(remove(path)==0 && remove(copy)==0);
#ifdef _WIN32
    assert(_rmdir(root)==0);
#else
    assert(rmdir(root)==0);
#endif
    assert(henka_memory_get_allocation_count()==before);
    puts("Dialogue asset deterministic round trip, malformed input, path ownership, atomic failure and unbounded multiline text PASS");
    return 0;
}
