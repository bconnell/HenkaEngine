#include <henka/persistence.h>
#ifdef _WIN32
#include <windows.h>
#else
#include <unistd.h>
#endif

henka_result henka_file_publish_new(const char* prepared_path,const char* destination_path)
{
    if (!prepared_path || !*prepared_path || !destination_path || !*destination_path)
        return HENKA_ERROR_INVALID_ARGUMENT;
#ifdef _WIN32
    if (!CreateHardLinkA(destination_path,prepared_path,NULL)) return HENKA_ERROR_PLATFORM;
#else
    if (link(prepared_path,destination_path)!=0) return HENKA_ERROR_PLATFORM;
#endif
    return HENKA_SUCCESS;
}
