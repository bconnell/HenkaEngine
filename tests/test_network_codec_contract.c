#include <henka/network.h>
#include "../engine/src/network/network_internal.h"

#include <stdio.h>
#include <string.h>

#define REQUIRE(x) do { if (!(x)) { fprintf(stderr, "%s:%d: %s\n", __FILE__, __LINE__, #x); return 1; } } while (0)

/* Independent wire protocol oracle: enumerate all uint8_t message tags and
 * their single legal channel; unknown tags have no legal channel. */
static int expected_channel(unsigned int tag)
{
    switch (tag)
    {
        case 1U: case 2U: case 3U: case 36U: return 0;
        case 16U: case 17U: case 18U: case 32U: case 35U: return 1;
        case 33U: case 34U: case 37U: return 2;
        default: return -1;
    }
}

int main(void)
{
    const uint8_t payload[] = {0xA5U, 0x5AU};
    uint8_t wire[] = {0x4BU, 0x4EU, 0x45U, 0x48U, 1U, 0U, 0U, 0U,
        2U, 0U, 0U, 0U, 0xA5U, 0x5AU};
    uint8_t encoded[sizeof(wire)];
    uint8_t untouched[sizeof(wire)];
    memset(untouched, 0xCC, sizeof(untouched));
    for (unsigned int channel = 0U; channel <= 255U; ++channel)
    {
        for (unsigned int tag = 0U; tag <= 255U; ++tag)
        {
            henka_network_message_view view;
            size_t size = 99U;
            const int legal = expected_channel(tag) == (int)channel;
            wire[6] = (uint8_t)channel;
            wire[7] = (uint8_t)tag;
            memcpy(encoded, untouched, sizeof(encoded));
            henka_result result = henka_network_message_encode(
                (henka_network_channel)channel, (henka_network_message_type)tag,
                payload, sizeof(payload), encoded, sizeof(encoded), &size);
            REQUIRE((result == HENKA_SUCCESS) == legal);
            if (legal)
            {
                REQUIRE(size == sizeof(wire) && memcmp(encoded, wire, size) == 0);
            }
            else
            {
                REQUIRE(size == 0U && memcmp(encoded, untouched, sizeof(encoded)) == 0);
            }
            result = henka_network_message_decode(wire, sizeof(wire), &view);
            REQUIRE((result == HENKA_SUCCESS) == legal);
            if (legal)
            {
                REQUIRE(view.payload_size == 2U && view.payload == wire + 12U);
                for (unsigned int actual = 0U; actual <= 255U; ++actual)
                {
                    result = henka_network_message_decode_transport(
                        wire, sizeof(wire), actual, &view);
                    REQUIRE((result == HENKA_SUCCESS) == (actual == channel));
                    if (actual != channel)
                        REQUIRE(view.payload == NULL && view.payload_size == 0U);
                }
            }
            else REQUIRE(view.payload == NULL && view.payload_size == 0U);
        }
    }
    puts("Network codec channel contract: PASS");
    return 0;
}
