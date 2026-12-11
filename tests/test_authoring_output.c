#include <stdbool.h>
#include <stdio.h>

static unsigned flush_calls, close_calls;
static int flush_result, close_result;
static FILE* expected;
static bool stream_match, real_io;
static int test_flush(FILE* file)
{
    ++flush_calls;
    stream_match = stream_match && file == expected;
    return real_io ? fflush(file) : flush_result;
}
static int test_close(FILE* file)
{
    ++close_calls;
    stream_match = stream_match && file == expected;
    return real_io ? fclose(file) : close_result;
}

#define fflush test_flush
#define fclose test_close
#include "authoring_output.h"
#undef fclose
#undef fflush

#define CHECK(x) do { if (!(x)) { fprintf(stderr, "line %d: %s\n", __LINE__, #x); return 1; } } while (0)

int main(void)
{
    /* Use an actual stream identity. The service doubles never consume it. */
    FILE* file = NULL;
#ifdef _WIN32
    CHECK(tmpfile_s(&file) == 0);
#else
    file = tmpfile();
#endif
    CHECK(file != NULL);
    expected = file;
    stream_match = true;
    for (unsigned iteration = 0U; iteration < 10000U; ++iteration)
    {
        for (unsigned bits = 0U; bits < 8U; ++bits)
        {
            const bool written = (bits & 1U) != 0U;
            flush_result = (bits & 2U) != 0U ? EOF : 0;
            close_result = (bits & 4U) != 0U ? EOF : 0;
            flush_calls = close_calls = 0U;
            CHECK(authoring_output_finish(file, written) == (written && !flush_result && !close_result));
            CHECK(flush_calls == (written ? 1U : 0U));
            CHECK(close_calls == 1U && stream_match);
        }
    }
    flush_calls = close_calls = 0U;
    CHECK(!authoring_output_finish(NULL, true) && !flush_calls && !close_calls);
    real_io = true;
    CHECK(fputs("owned temporary stream", file) >= 0);
    CHECK(authoring_output_finish(file, true));
    CHECK(flush_calls == 1U && close_calls == 1U && stream_match);
    puts("Authoring output: 80000 write/flush/close outcomes, null stream and real stdio passed");
    return 0;
}
