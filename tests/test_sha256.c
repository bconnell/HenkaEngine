#include <assert.h>
#include <stdint.h>
#include <string.h>
#include "../engine/src/core/sha256_internal.h"

int main(void)
{
    henka_sha256_state state;
    char hash[65];
    assert(henka_sha256_init(&state));
    assert(henka_sha256_final(&state, hash));
    assert(strcmp(hash,"E3B0C44298FC1C149AFBF4C8996FB92427AE41E4649B934CA495991B7852B855") == 0);
    assert(henka_sha256_init(&state));
    assert(henka_sha256_update(&state,"a",1));
    assert(henka_sha256_update(&state,NULL,0));
    assert(henka_sha256_update(&state,"bc",2));
    assert(henka_sha256_final(&state,hash));
    assert(strcmp(hash,"BA7816BF8F01CFEA414140DE5DAE2223B00361A396177A9CB410FF61F20015AD") == 0);
    assert(henka_sha256_init(&state));
    for (unsigned int i=0U;i<1000U;++i) {
        char bytes[1000]; memset(bytes,'a',sizeof(bytes));
        assert(henka_sha256_update(&state,bytes,sizeof(bytes)));
    }
    assert(henka_sha256_final(&state,hash));
    assert(strcmp(hash,"CDC76E5C9914FB9281A1C7E284D73E67F1809A48A497200E046D39CCC7112CD0") == 0);
    assert(henka_sha256_init(&state));
    assert(!henka_sha256_update(&state,NULL,1));
    assert(henka_sha256_final(&state,hash));
    assert(strcmp(hash,"E3B0C44298FC1C149AFBF4C8996FB92427AE41E4649B934CA495991B7852B855") == 0);
    assert(!henka_sha256_update(&state,"a",1));
    assert(!henka_sha256_final(&state,hash));
    assert(hash[0]=='\0');
    assert(henka_sha256_init(&state));
    state.bit_count = UINT64_MAX - 511U;
    state.block_size = 63U;
    assert(!henka_sha256_update(&state,"x",1));
    assert(state.bit_count == UINT64_MAX - 511U && state.block_size == 63U);
    assert(!henka_sha256_init(NULL));
    assert(!henka_sha256_update(NULL,"x",1));
    assert(!henka_sha256_final(NULL,hash) && hash[0]=='\0');
    return 0;
}
