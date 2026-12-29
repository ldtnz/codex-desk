#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include "setup_dns_packet.h"

int main(void)
{
    const uint8_t ip[4] = {192, 168, 4, 1};
    const uint8_t query[] = {0x12, 0x34, 1, 0, 0, 1, 0, 0, 0, 0, 0, 0, 4, 't', 'e', 's', 't', 0, 0, 1, 0, 1};
    uint8_t packet[512];
    memcpy(packet, query, sizeof(query));
    size_t length = setup_dns_reply(packet, sizeof(query), sizeof(packet), ip);
    assert(length == sizeof(query) + 16);
    assert(packet[0] == 0x12 && packet[1] == 0x34 && packet[7] == 1);
    assert(!memcmp(packet + length - 4, ip, 4));
    /* AAAA has a valid empty response, never a fabricated IPv6 answer. */
    memcpy(packet, query, sizeof(query)); packet[19] = 28;
    assert(setup_dns_reply(packet, sizeof(query), sizeof(packet), ip) == sizeof(query));
    assert(packet[7] == 0);
    /* Every truncation of a valid request is rejected. */
    for (size_t n = 0; n < sizeof(query); n++) {
        memcpy(packet, query, sizeof(query));
        assert(setup_dns_reply(packet, n, sizeof(packet), ip) == 0);
    }
    memcpy(packet, query, sizeof(query)); packet[12] = 0xc0;
    assert(setup_dns_reply(packet, sizeof(query), sizeof(packet), ip) == 0);
    memcpy(packet, query, sizeof(query));
    assert(setup_dns_reply(packet, sizeof(query), sizeof(query), ip) == 0);
    /* Exercise hostile datagrams under address and undefined-behavior sanitizers. */
    srand(7);
    for (int i = 0; i < 100000; i++) {
        size_t n = rand() % sizeof(packet);
        for (size_t j = 0; j < n; j++) packet[j] = rand();
        if (n > 12) { packet[2] = 1; packet[4] = 0; packet[5] = 1; }
        size_t reply = setup_dns_reply(packet, n, sizeof(packet), ip);
        assert(reply <= sizeof(packet));
    }
    puts("Setup DNS tests passed.");
}
