#include <assert.h>
#include "update_policy.h"

int main(void)
{
    assert(update_newer("1.3.1", "1.3.0"));
    assert(update_newer("1.10.0", "1.9.4"));
    assert(update_newer("2.0.0", "1.99.44"));
    assert(!update_newer("1.3.0", "1.3.0"));
    assert(!update_newer("1.3.0", "1.3.1"));
    assert(!update_newer("1.2.99", "1.3.0"));
    assert(!update_newer("1.4", "1.3.0"));
    assert(!update_newer("1.4.0-rc", "1.3.0"));
    assert(!update_newer("1.04.0", "1.3.0"));
    assert(!update_newer("4294967296.0.0", "1.3.0"));
    char malformed[32];
    memset(malformed, '0', sizeof malformed);
    assert(!update_newer(malformed, "1.3.0"));
    assert(!update_size(1, 0x270000));
    assert(!update_size(4096, 0x270000));
    assert(!update_size(8191, 0x270000));
    assert(update_size(8192, 0x270000));
    assert(!update_size(8193, 0x270000));
    assert(update_size(0x270000, 0x270000));
    assert(!update_size(0x271000, 0x270000));
    update_ticket_t t = {.value="synthetic", .peer=2, .expiry=200};
    assert(!update_redeem(&t, "synthetic", 0, 100));
    assert(!update_redeem(&t, "synthetic", 3, 100));
    assert(!update_redeem(&t, "", 2, 100));
    assert(!update_redeem(&t, "other", 2, 100));
    assert(!update_redeem(&t, "synthetic", 2, 200));
    assert(update_redeem(&t, "synthetic", 2, 199));
    assert(!update_redeem(&t, "synthetic", 2, 199));
    assert(!update_redeem(&t, "", 0, 199));
}
