#include "poll_policy.h"
#include <assert.h>
#include <stdio.h>

int main(void)
{
    unsigned errors = 0;
    poll_action_t a = poll_after(&errors, false, 0);
    assert(!a.reconnect && a.seconds == 65);
    a = poll_after(&errors, true, 0);
    assert(!a.reconnect && a.seconds == 15);
    a = poll_after(&errors, true, 0);
    assert(a.reconnect && a.seconds == 15);
    // Re-associating with an offline router must not cause a tight loop.
    for (int i = 3; i <= 50; ++i) {
        a = poll_after(&errors, true, 0);
        assert(a.seconds == 65 && a.reconnect == (i % 2 == 0));
    }
    // HTTP responses (including throttling) prove connectivity.
    a = poll_after(&errors, false, 900);
    assert(!errors && !a.reconnect && a.seconds == 900);
    a = poll_after(&errors, false, 20);
    assert(!a.reconnect && a.seconds == 65);
    a = poll_after(&errors, true, 0);
    assert(!a.reconnect && a.seconds == 15);
    a = poll_after(&errors, false, 0);
    assert(!a.reconnect && !errors && a.seconds == 65);
    puts("Poll recovery OK");
}
