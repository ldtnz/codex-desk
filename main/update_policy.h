#pragma once

#include <stdbool.h>
#include <stdint.h>
#include <stddef.h>
#include <string.h>

// The descriptor comes from the network and can lack a terminating NUL.
static inline bool update_version(const char *text, uint32_t parts[3])
{
    size_t i = 0;
    for (unsigned n = 0; n < 3; n++) {
        if (i == 32 || text[i] < '0' || text[i] > '9') return false;
        if (text[i] == '0' && i + 1 < 32 && text[i+1] >= '0' && text[i+1] <= '9') return false;
        uint32_t v = 0;
        while (i < 32 && text[i] >= '0' && text[i] <= '9') {
            unsigned digit = text[i++] - '0';
            if (v > (UINT32_MAX - digit) / 10) return false;
            v = v * 10 + digit;
        }
        if (i == 32 || text[i++] != (n == 2 ? '\0' : '.')) return false;
        parts[n] = v;
    }
    return true;
}

static inline bool update_newer(const char *next, const char *running)
{
    uint32_t a[3], b[3];
    if (!update_version(next, a) || !update_version(running, b)) return false;
    for (unsigned i = 0; i < 3; i++)
        if (a[i] != b[i]) return a[i] > b[i];
    return false;
}

static inline bool update_size(size_t n, size_t capacity)
{
    return n >= 8192 && n <= capacity && (n & 4095) == 0;
}

typedef struct {
    char value[33];
    uint32_t peer;
    int64_t expiry;
} update_ticket_t;

static inline bool update_redeem(update_ticket_t *ticket, const char *input, uint32_t peer, int64_t now)
{
    if (!peer || peer != ticket->peer || !ticket->value[0] || now >= ticket->expiry ||
        strcmp(input, ticket->value)) return false;
    *ticket = (update_ticket_t){0};
    return true;
}
