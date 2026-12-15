#include <assert.h>
int tx_duration_ok(long seconds);
int tx_timed_out(long seconds, double elapsed);
int main(void) {
    assert(tx_duration_ok(0));
    assert(tx_duration_ok(30));
    assert(tx_duration_ok(31));
    assert(tx_duration_ok(9999999));
    assert(!tx_duration_ok(-1));
    assert(!tx_duration_ok(10000000));
    assert(!tx_timed_out(0, 1e9));
    assert(!tx_timed_out(31, 30.9));
    assert(tx_timed_out(31, 31));
    assert(tx_timed_out(3600, 3600));
    assert(!tx_timed_out(3600, 3599.9));
}
