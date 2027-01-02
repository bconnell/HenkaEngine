#ifndef HENKA_SCRIPT_SOURCE_INTERNAL_H
#define HENKA_SCRIPT_SOURCE_INTERNAL_H
#include <henka/script_source.h>
#include <henka/script_backends.h>

/* Shared conversion for editor validation and behavior-asset creation. */
void henka_script_source_set_hks_diagnostic(
    henka_script_source_diagnostic* destination,henka_result result,
    const henka_hks_diagnostic* source);
#if HENKA_ENABLE_LUA
void henka_script_source_set_lua_diagnostic(
    henka_script_source_diagnostic* destination,henka_result result,
    const henka_lua_diagnostic* source);
#endif
#endif
