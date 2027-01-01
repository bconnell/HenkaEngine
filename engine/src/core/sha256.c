#include "sha256_internal.h"
#include <string.h>

static const uint32_t g_henka_sha256_round_constants[64U] =
{
    0x428a2f98U, 0x71374491U, 0xb5c0fbcfU, 0xe9b5dba5U,
    0x3956c25bU, 0x59f111f1U, 0x923f82a4U, 0xab1c5ed5U,
    0xd807aa98U, 0x12835b01U, 0x243185beU, 0x550c7dc3U,
    0x72be5d74U, 0x80deb1feU, 0x9bdc06a7U, 0xc19bf174U,
    0xe49b69c1U, 0xefbe4786U, 0x0fc19dc6U, 0x240ca1ccU,
    0x2de92c6fU, 0x4a7484aaU, 0x5cb0a9dcU, 0x76f988daU,
    0x983e5152U, 0xa831c66dU, 0xb00327c8U, 0xbf597fc7U,
    0xc6e00bf3U, 0xd5a79147U, 0x06ca6351U, 0x14292967U,
    0x27b70a85U, 0x2e1b2138U, 0x4d2c6dfcU, 0x53380d13U,
    0x650a7354U, 0x766a0abbU, 0x81c2c92eU, 0x92722c85U,
    0xa2bfe8a1U, 0xa81a664bU, 0xc24b8b70U, 0xc76c51a3U,
    0xd192e819U, 0xd6990624U, 0xf40e3585U, 0x106aa070U,
    0x19a4c116U, 0x1e376c08U, 0x2748774cU, 0x34b0bcb5U,
    0x391c0cb3U, 0x4ed8aa4aU, 0x5b9cca4fU, 0x682e6ff3U,
    0x748f82eeU, 0x78a5636fU, 0x84c87814U, 0x8cc70208U,
    0x90befffaU, 0xa4506cebU, 0xbef9a3f7U, 0xc67178f2U
};

static uint32_t henka_sha256_rotr32(uint32_t value, unsigned int amount)
{
    return (value >> amount) | (value << (32U - amount));
}

static uint32_t henka_sha256_read_be32(const uint8_t* bytes)
{
    return ((uint32_t)bytes[0] << 24U) |
        ((uint32_t)bytes[1] << 16U) |
        ((uint32_t)bytes[2] << 8U) |
        (uint32_t)bytes[3];
}

static void henka_sha256_transform(henka_sha256_state* state, const uint8_t block[64U])
{
    uint32_t schedule[64U];
    uint32_t a;
    uint32_t b;
    uint32_t c;
    uint32_t d;
    uint32_t e;
    uint32_t f;
    uint32_t g;
    uint32_t h;
    size_t index;

    for (index = 0U; index < 16U; ++index)
    {
        schedule[index] = henka_sha256_read_be32(&block[index * 4U]);
    }
    for (index = 16U; index < 64U; ++index)
    {
        const uint32_t x = schedule[index - 15U];
        const uint32_t y = schedule[index - 2U];
        const uint32_t s0 = henka_sha256_rotr32(x, 7U) ^ henka_sha256_rotr32(x, 18U) ^ (x >> 3U);
        const uint32_t s1 = henka_sha256_rotr32(y, 17U) ^ henka_sha256_rotr32(y, 19U) ^ (y >> 10U);
        schedule[index] = schedule[index - 16U] + s0 + schedule[index - 7U] + s1;
    }

    a = state->words[0];
    b = state->words[1];
    c = state->words[2];
    d = state->words[3];
    e = state->words[4];
    f = state->words[5];
    g = state->words[6];
    h = state->words[7];
    for (index = 0U; index < 64U; ++index)
    {
        const uint32_t sum1 = henka_sha256_rotr32(e, 6U) ^ henka_sha256_rotr32(e, 11U) ^ henka_sha256_rotr32(e, 25U);
        const uint32_t choose = (e & f) ^ ((~e) & g);
        const uint32_t temp1 = h + sum1 + choose + g_henka_sha256_round_constants[index] + schedule[index];
        const uint32_t sum0 = henka_sha256_rotr32(a, 2U) ^ henka_sha256_rotr32(a, 13U) ^ henka_sha256_rotr32(a, 22U);
        const uint32_t majority = (a & b) ^ (a & c) ^ (b & c);
        const uint32_t temp2 = sum0 + majority;
        h = g;
        g = f;
        f = e;
        e = d + temp1;
        d = c;
        c = b;
        b = a;
        a = temp1 + temp2;
    }
    state->words[0] += a;
    state->words[1] += b;
    state->words[2] += c;
    state->words[3] += d;
    state->words[4] += e;
    state->words[5] += f;
    state->words[6] += g;
    state->words[7] += h;
}

static void henka_sha256_update_bytes(henka_sha256_state* state, const uint8_t* bytes, size_t byte_count)
{
    size_t offset = 0U;
    while (offset < byte_count)
    {
        size_t remaining = sizeof(state->block) - state->block_size;
        size_t copy_size = byte_count - offset;
        if (copy_size > remaining)
        {
            copy_size = remaining;
        }
        memcpy(&state->block[state->block_size], &bytes[offset], copy_size);
        state->block_size += copy_size;
        offset += copy_size;
        if (state->block_size == sizeof(state->block))
        {
            henka_sha256_transform(state, state->block);
            state->bit_count += 512U;
            state->block_size = 0U;
        }
    }
}

bool henka_sha256_init(henka_sha256_state* state)
{
    if (!state) return false;
    *state = (henka_sha256_state){
        {0x6a09e667U, 0xbb67ae85U, 0x3c6ef372U, 0xa54ff53aU,
         0x510e527fU, 0x9b05688cU, 0x1f83d9abU, 0x5be0cd19U},
        0U, {0U}, 0U, true};
    return true;
}

static bool henka_sha256_state_valid(const henka_sha256_state* state)
{
    return state && state->initialized && state->block_size < sizeof(state->block) &&
        state->bit_count % 512U == 0U && state->block_size <= (UINT64_MAX - state->bit_count) / 8U;
}

bool henka_sha256_update(henka_sha256_state* state, const void* bytes, size_t byte_count)
{
    if (!henka_sha256_state_valid(state) || (!bytes && byte_count) ||
        byte_count > (UINT64_MAX - state->bit_count) / 8U - state->block_size)
        return false;
    henka_sha256_update_bytes(state, (const uint8_t*)bytes, byte_count);
    return true;
}

bool henka_sha256_final(henka_sha256_state* state, char out_hex[65U])
{
    static const char hex[] = "0123456789ABCDEF";
    uint64_t total_bits;
    size_t index;
    if (!out_hex) return false;
    out_hex[0] = '\0';
    if (!henka_sha256_state_valid(state)) return false;
    total_bits = state->bit_count + (uint64_t)state->block_size * 8U;
    state->block[state->block_size++] = 0x80U;
    if (state->block_size > 56U)
    {
        memset(&state->block[state->block_size], 0, sizeof(state->block) - state->block_size);
        henka_sha256_transform(state, state->block);
        state->block_size = 0U;
    }
    memset(&state->block[state->block_size], 0, 56U - state->block_size);
    for (index = 0U; index < 8U; ++index)
    {
        state->block[63U - index] = (uint8_t)(total_bits >> (index * 8U));
    }
    henka_sha256_transform(state, state->block);
    for (index = 0U; index < 8U; ++index)
    {
        const uint32_t word = state->words[index];
        const size_t output_index = index * 8U;
        out_hex[output_index] = hex[(word >> 28U) & 0x0fU];
        out_hex[output_index + 1U] = hex[(word >> 24U) & 0x0fU];
        out_hex[output_index + 2U] = hex[(word >> 20U) & 0x0fU];
        out_hex[output_index + 3U] = hex[(word >> 16U) & 0x0fU];
        out_hex[output_index + 4U] = hex[(word >> 12U) & 0x0fU];
        out_hex[output_index + 5U] = hex[(word >> 8U) & 0x0fU];
        out_hex[output_index + 6U] = hex[(word >> 4U) & 0x0fU];
        out_hex[output_index + 7U] = hex[word & 0x0fU];
    }
    out_hex[64U] = '\0';
    state->initialized = false;
    return true;
}
