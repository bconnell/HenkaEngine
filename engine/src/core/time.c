#if !defined(_WIN32) && !defined(_POSIX_C_SOURCE)
#define _POSIX_C_SOURCE 200809L
#endif

#include <henka/time.h>

#include <math.h>
#include <time.h>

#if defined(_WIN32)
#ifndef _WIN32_WINNT
#define _WIN32_WINNT 0x0600
#endif
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#endif

/* Fractional conversion uses integer carry/remainder rather than overflow
 * or a floating approximation. The fraction is always < 10^9. */
static uint64_t henka_time_fraction_ns(uint64_t remainder,uint64_t frequency)
{
    const uint64_t scale=UINT64_C(1000000000);
    if(remainder<=UINT64_MAX/scale)return remainder*scale/frequency;
    uint64_t quotient=0U,acc=0U;
    for(unsigned bit=30U;bit>0U;--bit)
    {
        quotient*=2U;
        if(acc>=frequency-acc){acc-=frequency-acc;++quotient;}
        else acc+=acc;
        if((scale>>(bit-1U))&1U)
        {
            if(acc>=frequency-remainder){acc-=frequency-remainder;++quotient;}
            else acc+=remainder;
        }
    }
    return quotient;
}

henka_result henka_time_counter_to_nanoseconds(uint64_t counter,uint64_t frequency,uint64_t* out)
{
    if(!out)return HENKA_ERROR_INVALID_ARGUMENT;
    *out=0U;
    if(!frequency)return HENKA_ERROR_INVALID_ARGUMENT;
    const uint64_t scale=UINT64_C(1000000000);
    const uint64_t whole=counter/frequency;
    if(whole>UINT64_MAX/scale)return HENKA_ERROR_NUMERIC_RANGE;
    const uint64_t base=whole*scale,part=henka_time_fraction_ns(counter%frequency,frequency);
    if(part>UINT64_MAX-base)return HENKA_ERROR_NUMERIC_RANGE;
    *out=base+part;
    return HENKA_SUCCESS;
}

henka_result henka_time_monotonic_now_ns(uint64_t* out)
{
    if(!out)return HENKA_ERROR_INVALID_ARGUMENT;
    *out=0U;
#if defined(_WIN32)
    LARGE_INTEGER counter,frequency;
    if(QueryPerformanceFrequency(&frequency)==0 || frequency.QuadPart<=0 ||
        QueryPerformanceCounter(&counter)==0 || counter.QuadPart<0)return HENKA_ERROR_PLATFORM;
    return henka_time_counter_to_nanoseconds((uint64_t)counter.QuadPart,(uint64_t)frequency.QuadPart,out);
#elif defined(CLOCK_MONOTONIC)
    struct timespec value;
    if(clock_gettime(CLOCK_MONOTONIC,&value)!=0 || value.tv_sec<0 ||
        value.tv_nsec<0 || value.tv_nsec>=1000000000L)return HENKA_ERROR_PLATFORM;
    const uint64_t scale=UINT64_C(1000000000);
    if((uintmax_t)value.tv_sec>UINT64_MAX/scale)return HENKA_ERROR_NUMERIC_RANGE;
    const uint64_t base=(uint64_t)value.tv_sec*scale;
    if((uint64_t)value.tv_nsec>UINT64_MAX-base)return HENKA_ERROR_NUMERIC_RANGE;
    *out=base+(uint64_t)value.tv_nsec;
    return HENKA_SUCCESS;
#else
    return HENKA_ERROR_PLATFORM;
#endif
}

static double henka_time_now_seconds_internal(void)
{
    uint64_t ns=0U;
    if(henka_time_monotonic_now_ns(&ns)==HENKA_SUCCESS)return (double)ns/1000000000.0;
#if defined(_WIN32)
    return (double)GetTickCount64()/1000.0;
#else
    struct timespec value;
    if(timespec_get(&value,TIME_UTC)==TIME_UTC)
        return (double)value.tv_sec+((double)value.tv_nsec/1000000000.0);
    return 0.0;
#endif
}

void henka_time_reset(henka_time_state* state)
{
    if (state == NULL)
    {
        return;
    }

    state->delta_seconds = 0.0;
    state->total_seconds = 0.0;
    state->last_tick_seconds = henka_time_now_seconds_internal();
    state->frame_index = 0U;
    state->initialized = true;
}

void henka_time_tick(henka_time_state* state)
{
    double now_seconds;

    if (state == NULL)
    {
        return;
    }

    if (!state->initialized)
    {
        henka_time_reset(state);
        return;
    }

    now_seconds = henka_time_now_seconds_internal();
    if (!isfinite(now_seconds))
    {
        state->delta_seconds = 0.0;
        state->frame_index += 1U;
        return;
    }

    state->delta_seconds = now_seconds - state->last_tick_seconds;
    if (!isfinite(state->delta_seconds) || state->delta_seconds < 0.0)
    {
        state->delta_seconds = 0.0;
    }

    state->total_seconds += state->delta_seconds;
    state->last_tick_seconds = now_seconds;
    state->frame_index += 1U;
}
