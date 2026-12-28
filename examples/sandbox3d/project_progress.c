#if !defined(_WIN32)
#ifndef _XOPEN_SOURCE
#define _XOPEN_SOURCE 700
#endif
#endif
#include "project_progress.h"
#include "project_path.h"
#include "project_scene_catalog.h"

#include <SDL3/SDL_filesystem.h>
#include <SDL3/SDL_stdinc.h>
#include <henka/memory.h>
#include <henka/persistence.h>
#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#ifdef _WIN32
#include <windows.h>
#include <shlobj.h>
#else
#include <fcntl.h>
#include <sys/file.h>
#include <sys/stat.h>
#include <unistd.h>
#endif

struct sandbox3d_project_progress_lock
{
    char* io_root;
#ifdef _WIN32
    HANDLE handle;
#else
    int fd;
#endif
};

#ifdef _WIN32
static henka_result utf8_to_wide(const char* path,wchar_t out[HENKA_SCENE_DOCUMENT_MAX_PATH_BYTES])
{
    if (!path || !*path) return HENKA_ERROR_INVALID_ARGUMENT;
    return MultiByteToWideChar(CP_UTF8,MB_ERR_INVALID_CHARS,path,-1,out,
        HENKA_SCENE_DOCUMENT_MAX_PATH_BYTES)>0 ? HENKA_SUCCESS : HENKA_ERROR_PLATFORM;
}
static henka_result wide_to_utf8(const wchar_t* path,char** out)
{
    *out=NULL;
    const int count=WideCharToMultiByte(CP_UTF8,WC_ERR_INVALID_CHARS,path,-1,NULL,0,NULL,NULL);
    if (count<=0) return HENKA_ERROR_PLATFORM;
    char* bytes=henka_malloc((size_t)count);
    if (!bytes) return HENKA_ERROR_OUT_OF_MEMORY;
    if (WideCharToMultiByte(CP_UTF8,WC_ERR_INVALID_CHARS,path,-1,bytes,count,NULL,NULL)!=count)
    { henka_free(bytes); return HENKA_ERROR_PLATFORM; }
    *out=bytes;
    return HENKA_SUCCESS;
}
#endif

henka_result sandbox3d_project_progress_validate_options(const char* project_id,const char* slot)
{
    if (!project_id) return HENKA_ERROR_INVALID_ARGUMENT;
    const size_t length=strlen(project_id);
    if (!length || length>64U) return HENKA_ERROR_INVALID_ARGUMENT;
    for (size_t i=0U;i<length;++i)
        if (!((project_id[i]>='a' && project_id[i]<='z') ||
              (project_id[i]>='0' && project_id[i]<='9') ||
              project_id[i]=='-' || project_id[i]=='_'))
            return HENKA_ERROR_INVALID_ARGUMENT;
    /* HCP1 validates the identity again on read/write. Reuse the existing
     * slot-name authority here, without creating or opening a path. */
    char* path=NULL;
    const henka_result result=henka_save_data_build_slot_path(".",slot,&path);
    henka_free(path);
    return result;
}

/* Resolve the existing directory itself, not the spelling of its aliases.
 * Only genuine missing components allow walking to a parent. */
static henka_result canonical_directory(const char* path,char** out,bool* missing)
{
    *out=NULL; *missing=false;
#ifdef _WIN32
    wchar_t wide[HENKA_SCENE_DOCUMENT_MAX_PATH_BYTES],canonical[HENKA_SCENE_DOCUMENT_MAX_PATH_BYTES];
    henka_result result=utf8_to_wide(path,wide);
    if (result!=HENKA_SUCCESS) return result;
    const DWORD attributes=GetFileAttributesW(wide);
    if (attributes==INVALID_FILE_ATTRIBUTES)
    {
        const DWORD error=GetLastError();
        if (error==ERROR_PATH_NOT_FOUND || error==ERROR_FILE_NOT_FOUND)
        { *missing=true; return HENKA_SUCCESS; }
        return HENKA_ERROR_PLATFORM;
    }
    if (!(attributes&FILE_ATTRIBUTE_DIRECTORY)) return HENKA_ERROR_INVALID_ARGUMENT;
    HANDLE handle=CreateFileW(wide,FILE_READ_ATTRIBUTES,FILE_SHARE_READ|FILE_SHARE_WRITE|FILE_SHARE_DELETE,
        NULL,OPEN_EXISTING,FILE_FLAG_BACKUP_SEMANTICS,NULL);
    if (handle==INVALID_HANDLE_VALUE) return HENKA_ERROR_PLATFORM;
    const DWORD count=GetFinalPathNameByHandleW(handle,canonical,HENKA_SCENE_DOCUMENT_MAX_PATH_BYTES,
        FILE_NAME_NORMALIZED|VOLUME_NAME_GUID);
    const BOOL closed=CloseHandle(handle);
    if (!count || count>=HENKA_SCENE_DOCUMENT_MAX_PATH_BYTES || !closed) return HENKA_ERROR_PLATFORM;
    return wide_to_utf8(canonical,out);
#else
    struct stat info;
    if (lstat(path,&info)!=0)
    {
        if (errno==ENOENT) { *missing=true; return HENKA_SUCCESS; }
        return HENKA_ERROR_PLATFORM;
    }
    char* resolved=realpath(path,NULL);
    if (!resolved) return HENKA_ERROR_PLATFORM;
    henka_result result=stat(resolved,&info)==0 && S_ISDIR(info.st_mode)
        ? henka_path_resolve(NULL,resolved,out) : HENKA_ERROR_INVALID_ARGUMENT;
    free(resolved);
    return result;
#endif
}

static bool separator(char ch)
{
#ifdef _WIN32
    return ch=='/' || ch=='\\';
#else
    return ch=='/';
#endif
}

/* Compare canonical directory paths at a full component boundary. The
 * existing project path equality policy handles Windows case aliases. */
static henka_result contains_directory(const char* parent,const char* child,bool* contains)
{
    *contains=false;
#ifdef _WIN32
    size_t len=strlen(parent);
    const size_t child_len=strlen(child);
    while (len>1U && separator(parent[len-1U])) --len;
    if (len>child_len || (len<child_len && !separator(parent[len-1U]) && !separator(child[len])))
        return HENKA_SUCCESS;
    if (len>=HENKA_SCENE_DOCUMENT_MAX_PATH_BYTES) return HENKA_ERROR_LIMIT;
    char prefix[HENKA_SCENE_DOCUMENT_MAX_PATH_BYTES],base[HENKA_SCENE_DOCUMENT_MAX_PATH_BYTES];
    memcpy(prefix,child,len); prefix[len]='\0';
    memcpy(base,parent,len); base[len]='\0';
    return sandbox3d_project_path_equal(base,prefix,contains);
#else
    /* Directory identities also catch a bind alias of the project directory,
     * where two physical ancestor spellings need not share a text prefix. */
    struct stat target;
    if (stat(parent,&target)!=0 || !S_ISDIR(target.st_mode)) return HENKA_ERROR_PLATFORM;
    char* cursor=NULL;
    henka_result result=henka_path_resolve(NULL,child,&cursor);
    while (result==HENKA_SUCCESS)
    {
        struct stat current;
        if (stat(cursor,&current)!=0 || !S_ISDIR(current.st_mode))
        { result=HENKA_ERROR_PLATFORM; break; }
        if (target.st_dev==current.st_dev && target.st_ino==current.st_ino)
        { *contains=true; break; }
        char* slash=strrchr(cursor,'/');
        if (!slash || (slash==cursor && !slash[1])) break;
        if (slash==cursor) slash[1]='\0';
        else *slash='\0';
    }
    henka_free(cursor);
    return result;
#endif
}

henka_result sandbox3d_project_progress_validate_disjoint(const char* project,const char* pref,bool allow_missing)
{
    if (!project || !*project || !pref || !*pref) return HENKA_ERROR_INVALID_ARGUMENT;
    char *authored=NULL,*ancestor=NULL,*candidate=NULL;
    bool missing=false,trimmed=false,inside=false;
    henka_result result=canonical_directory(project,&authored,&missing);
    if (result==HENKA_SUCCESS && missing) result=HENKA_ERROR_INVALID_ARGUMENT;
    if (result==HENKA_SUCCESS) result=henka_path_resolve(NULL,pref,&candidate);
    while (result==HENKA_SUCCESS)
    {
        result=canonical_directory(candidate,&ancestor,&missing);
        if (result!=HENKA_SUCCESS || !missing) break;
        if (!allow_missing) { result=HENKA_ERROR_INVALID_ARGUMENT; break; }
        char* parent=NULL;
        result=henka_path_parent_directory(candidate,&parent);
        if (result==HENKA_SUCCESS && (!parent || !*parent || !strcmp(parent,candidate)))
            result=HENKA_ERROR_INVALID_ARGUMENT;
        henka_free(candidate); candidate=parent; trimmed=true;
    }
    if (result==HENKA_SUCCESS) result=contains_directory(authored,ancestor,&inside);
    if (result==HENKA_SUCCESS && inside) result=HENKA_ERROR_INVALID_ARGUMENT;
    if (result==HENKA_SUCCESS && !trimmed) result=contains_directory(ancestor,authored,&inside);
    if (result==HENKA_SUCCESS && inside) result=HENKA_ERROR_INVALID_ARGUMENT;
    henka_free(candidate); henka_free(ancestor); henka_free(authored);
    return result;
}

/* SDL's known desktop platform policy is preflighted before its creating
 * GetPrefPath call. This does not add a configurable project-relative root. */
/* An unset or redirected environment is not an authorization to create
 * directories through unresolved '.'/'..' components. */
#if defined(_WIN32) || defined(__linux__)
static bool clean_absolute_preference_base(const char* path)
{
    if (!path || !*path) return false;
#ifndef _WIN32
    if (*path!='/') return false;
#endif
    const char* segment=path;
    for (const char* at=path;;++at)
    {
        if (*at && !separator(*at)) continue;
        const size_t length=(size_t)(at-segment);
        if ((length==1U && segment[0]=='.') ||
            (length==2U && segment[0]=='.' && segment[1]=='.')) return false;
        if (!*at) break;
        segment=at+1;
    }
    return true;
}
#endif

static henka_result prospective_user_root(char** out)
{
#ifdef _WIN32
    wchar_t folder[MAX_PATH];
    if (!SUCCEEDED(SHGetFolderPathW(NULL,CSIDL_APPDATA,NULL,SHGFP_TYPE_CURRENT,folder)))
        return HENKA_ERROR_PLATFORM;
    char* base=NULL;
    henka_result result=wide_to_utf8(folder,&base);
    if (result==HENKA_SUCCESS && !clean_absolute_preference_base(base)) result=HENKA_ERROR_INVALID_ARGUMENT;
    if (result==HENKA_SUCCESS) result=henka_path_resolve(base,"Henka/Player",out);
    henka_free(base);
    return result;
#elif defined(__linux__)
    const char* base=SDL_getenv("XDG_DATA_HOME");
    if (base) return clean_absolute_preference_base(base) ? henka_path_resolve(base,"Henka/Player",out) : HENKA_ERROR_INVALID_ARGUMENT;
    base=SDL_getenv("HOME");
    return clean_absolute_preference_base(base) ? henka_path_resolve(base,".local/share/Henka/Player",out) : HENKA_ERROR_INVALID_ARGUMENT;
#else
    (void)out;
    return HENKA_ERROR_PLATFORM;
#endif
}

henka_result sandbox3d_project_progress_resolve_user_root(const char* project,char** out)
{
    if (!out) return HENKA_ERROR_INVALID_ARGUMENT;
    *out=NULL;
    char* prospective=NULL;
    henka_result result=prospective_user_root(&prospective);
    if (result==HENKA_SUCCESS) result=sandbox3d_project_progress_validate_disjoint(project,prospective,true);
    henka_free(prospective);
    if (result!=HENKA_SUCCESS) return result;
    char* actual=SDL_GetPrefPath("Henka","Player");
    if (!actual) return HENKA_ERROR_PLATFORM;
    result=sandbox3d_project_progress_validate_disjoint(project,actual,false);
    if (result==HENKA_SUCCESS) result=henka_path_resolve(NULL,actual,out);
    SDL_free(actual);
    return result;
}

/* HCP1's existing filesystem functions use native narrow paths on Windows.
 * Convert only when losslessly representable; do not quietly write to a
 * differently decoded UTF-8 path or use a fallback project directory. */
static henka_result native_io_root(const char* utf8,char** out)
{
#ifdef _WIN32
    if (GetACP()!=CP_UTF8)
    {
        wchar_t wide[HENKA_SCENE_DOCUMENT_MAX_PATH_BYTES];
        henka_result result=utf8_to_wide(utf8,wide);
        if (result!=HENKA_SUCCESS) return result;
        BOOL substituted=FALSE;
        const int count=WideCharToMultiByte(CP_ACP,WC_NO_BEST_FIT_CHARS,wide,-1,NULL,0,NULL,&substituted);
        if (count<=0 || substituted) return HENKA_ERROR_PLATFORM;
        char* bytes=henka_malloc((size_t)count);
        if (!bytes) return HENKA_ERROR_OUT_OF_MEMORY;
        if (WideCharToMultiByte(CP_ACP,WC_NO_BEST_FIT_CHARS,wide,-1,bytes,count,NULL,&substituted)!=count || substituted)
        { henka_free(bytes); return HENKA_ERROR_PLATFORM; }
        *out=bytes;
        return HENKA_SUCCESS;
    }
#endif
    return henka_path_resolve(NULL,utf8,out);
}

henka_result sandbox3d_project_progress_lock_acquire(const char* project,const char* pref,const char* slot,
    sandbox3d_project_progress_lock** out)
{
    if (!out) return HENKA_ERROR_INVALID_ARGUMENT;
    *out=NULL;
    henka_result result=sandbox3d_project_progress_validate_disjoint(project,pref,false);
    if (result!=HENKA_SUCCESS) return result;
    sandbox3d_project_progress_lock* lock=henka_calloc(1U,sizeof(*lock));
    if (!lock) return HENKA_ERROR_OUT_OF_MEMORY;
#ifdef _WIN32
    lock->handle=INVALID_HANDLE_VALUE;
#else
    lock->fd=-1;
#endif
    char *path=NULL,*slot_path=NULL;
    char relative[112];
    result=native_io_root(pref,&lock->io_root);
    /* Existing save-slot builder owns slot syntax and reserved-name policy. */
    if (result==HENKA_SUCCESS) result=henka_save_data_build_slot_path(lock->io_root,slot,&slot_path);
    if (result==HENKA_SUCCESS)
    {
        const int count=snprintf(relative,sizeof(relative),"saves/%s.save.lock",slot);
        if (count<0 || (size_t)count>=sizeof(relative)) result=HENKA_ERROR_LIMIT;
    }
    if (result==HENKA_SUCCESS) result=henka_path_resolve_confined_file(lock->io_root,relative,true,&path);
    if (result==HENKA_SUCCESS) result=henka_path_ensure_parent_directory(path);
    if (result==HENKA_SUCCESS)
    {
        henka_free(path); path=NULL;
        result=henka_path_resolve_confined_file(lock->io_root,relative,true,&path);
    }
    if (result==HENKA_SUCCESS)
    {
#ifdef _WIN32
        lock->handle=CreateFileA(path,GENERIC_READ|GENERIC_WRITE,0,NULL,OPEN_ALWAYS,
            FILE_ATTRIBUTE_NORMAL|FILE_FLAG_OPEN_REPARSE_POINT,NULL);
        BY_HANDLE_FILE_INFORMATION info;
        if (lock->handle==INVALID_HANDLE_VALUE || !GetFileInformationByHandle(lock->handle,&info) ||
            (info.dwFileAttributes&(FILE_ATTRIBUTE_REPARSE_POINT|FILE_ATTRIBUTE_DIRECTORY|FILE_ATTRIBUTE_DEVICE)) ||
            info.nFileSizeHigh || info.nFileSizeLow || info.nNumberOfLinks!=1U)
            result=HENKA_ERROR_INVALID_STATE;
#else
        lock->fd=open(path,O_RDWR|O_CREAT|O_CLOEXEC|O_NOFOLLOW,0600);
        struct stat info;
        if (lock->fd<0 || fstat(lock->fd,&info)!=0 || !S_ISREG(info.st_mode) || info.st_size!=0 || info.st_nlink!=1 ||
            flock(lock->fd,LOCK_EX|LOCK_NB)!=0)
            result=HENKA_ERROR_INVALID_STATE;
#endif
    }
    henka_free(path); henka_free(slot_path);
    if (result!=HENKA_SUCCESS) sandbox3d_project_progress_lock_release(lock);
    else *out=lock;
    return result;
}

void sandbox3d_project_progress_lock_release(sandbox3d_project_progress_lock* lock)
{
    if (!lock) return;
#ifdef _WIN32
    if (lock->handle!=INVALID_HANDLE_VALUE) (void)CloseHandle(lock->handle);
#else
    if (lock->fd>=0) (void)close(lock->fd);
#endif
    henka_free(lock->io_root); henka_free(lock);
}

const char* sandbox3d_project_progress_lock_get_io_root(const sandbox3d_project_progress_lock* lock)
{
    return lock ? lock->io_root : NULL;
}

henka_result sandbox3d_project_progress_canonical_scene(const char* project,const char* loaded_scene,
    char out[HENKA_SCENE_DOCUMENT_MAX_PATH_BYTES])
{
    if (!out) return HENKA_ERROR_INVALID_ARGUMENT;
    out[0]='\0';
    sandbox3d_project_scene_catalog* catalog=henka_malloc(sizeof(*catalog));
    if (!catalog) return HENKA_ERROR_OUT_OF_MEMORY;
    henka_result result=sandbox3d_project_scene_catalog_build(project,catalog);
    size_t matches=0U;
    const char* canonical=NULL;
    for (size_t i=0U;result==HENKA_SUCCESS && i<catalog->count;++i)
    {
        bool equal=false;
        result=sandbox3d_project_path_equal(loaded_scene,catalog->entries[i].relative_path,&equal);
        if (result==HENKA_SUCCESS && equal) { ++matches; canonical=catalog->entries[i].relative_path; }
    }
    if (result==HENKA_SUCCESS && matches!=1U) result=HENKA_ERROR_INVALID_ARGUMENT;
    if (result==HENKA_SUCCESS) memcpy(out,canonical,strlen(canonical)+1U);
    henka_free(catalog);
    return result;
}
