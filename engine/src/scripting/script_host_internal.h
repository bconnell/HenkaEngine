#ifndef HENKA_SCRIPT_HOST_INTERNAL_H
#define HENKA_SCRIPT_HOST_INTERNAL_H
#include <henka/script.h>

/* Dialogue lifecycle only: same State authority through a temporary
 * candidate, all other host effects rejected until end. */
henka_result henka_script_host_begin_dialogue_state(henka_script_host* host);
henka_result henka_script_host_end_dialogue_state(henka_script_host* host,bool commit);
#endif
