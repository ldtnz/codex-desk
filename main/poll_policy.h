#pragma once
#include <stdbool.h>
#include <stdint.h>

enum { POLL_SECONDS = 65 };

typedef struct {
    int64_t seconds;
    bool reconnect;
} poll_action_t;

// Only transport failures justify rejoining Wi-Fi. A working connection
// serving an HTTP error, expired snapshot or throttling response stays up.
static inline poll_action_t poll_after(unsigned *failures, bool unreachable, int64_t retry_after)
{
    if (unreachable) ++*failures;
    else *failures = 0;
    // Recover quickly from an isolated timeout, then keep the usual cadence
    // during an outage. A Wi-Fi association alone doesn't prove Internet access.
    int64_t wait = *failures == 1 || *failures == 2 ? 15 : POLL_SECONDS;
    return (poll_action_t){
        .seconds = retry_after > wait ? retry_after : wait,
        .reconnect = unreachable && (*failures % 2 == 0)
    };
}
