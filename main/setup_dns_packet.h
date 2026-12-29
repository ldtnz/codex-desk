#pragma once
#include <stddef.h>
#include <stdint.h>
#include <string.h>

/* Single, uncompressed DNS question. Unknown types receive an empty answer; malformed packets
 * are dropped. Byte access avoids unaligned reads on the C6. The AP address is in network order. */
static inline size_t setup_dns_reply(uint8_t *packet, size_t length, size_t capacity, const uint8_t ip[4])
{
    if (length < 17 || length > capacity || (packet[2] & 0xf8) || packet[4] || packet[5] != 1) return 0;
    size_t at = 12;
    while (at < length && packet[at]) {
        unsigned label = packet[at++];
        if (label > 63 || at + label >= length) return 0;
        at += label;
    }
    if (at >= length || at - 12 > 254 || at + 5 > length) return 0;
    at++;
    unsigned type = (packet[at] << 8) | packet[at + 1];
    if (packet[at + 2] || packet[at + 3] != 1) return 0;
    size_t end = at + 4;
    if (type == 1 && end + 16 > capacity) return 0;
    packet[2] = 0x84 | (packet[2] & 1); packet[3] = 0;
    memset(packet + 6, 0, 6);
    if (type != 1) return end;
    packet[7] = 1;
    const uint8_t answer[] = { 0xc0, 0x0c, 0, 1, 0, 1, 0, 0, 0, 0, 0, 4 };
    memcpy(packet + end, answer, sizeof(answer));
    memcpy(packet + end + sizeof(answer), ip, 4);
    return end + 16;
}
