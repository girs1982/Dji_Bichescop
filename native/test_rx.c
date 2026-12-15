#define main receiver_main
#include "main.c"
#undef main
#include <assert.h>

int main(void)
{
    struct options o;
    char *bad[] = {"rx", "--seconds", "nan", NULL};
    char *good[] = {"rx", "--input", "x", "--format", "cs8", NULL};
    assert(parse_options(3, bad, &o) < 0);
    optind = 1;
    assert(parse_options(5, good, &o) == 0);
    assert(o.rate == 20000000 && o.gain == 20 && o.lna == 16);
    char *bad_frequency[] = {"rx", "--frequency", "7000000000", NULL};
    optind = 1;
    assert(parse_options(3, bad_frequency, &o) < 0);
    optind = 1;
    assert(parse_options(5, good, &o) == 0);
    char *offline_rate[] = {"rx", "--input", "x", "--sample-rate", "50e6", NULL};
    optind = 1;
    assert(parse_options(5, offline_rate, &o) == 0);
    optind = 1;
    assert(parse_options(5, good, &o) == 0);
    struct receiver r = {0};
    assert(queue_init(&r) == 0);
    r.accepting = 1;
    r.epoch = 7;
    r.frequency = 2414500000ULL;
    int8_t bytes[4] = {-128, 127, 0, 1};
    hackrf_transfer transfer = {.rx_ctx = &r, .buffer = (uint8_t *)bytes,
                               .valid_length = sizeof bytes};
    for (unsigned i = 0; i < QUEUE_BLOCKS; ++i) assert(rx_callback(&transfer) == 0);
    assert(r.used == QUEUE_BLOCKS);
    assert(rx_callback(&transfer) == 0);
    assert(r.dropped == 1 && r.sequence == QUEUE_BLOCKS + 1);
    assert(r.blocks[0].epoch == 7 && r.blocks[0].frequency == r.frequency);
    assert(memcmp(r.blocks[0].data, bytes, sizeof bytes) == 0);
    r.accepting = 0;
    rx_callback(&transfer);
    assert(r.used == QUEUE_BLOCKS);
    queue_destroy(&r);

    r = (struct receiver){.options = &o, .epoch = 1, .accepting = 1};
    assert(queue_init(&r) == 0);
    transfer.rx_ctx = &r;
    for (unsigned i = 0; i < QUEUE_BLOCKS; ++i) rx_callback(&transfer);
    pthread_t thread;
    assert(pthread_create(&thread, NULL, worker, &r) == 0);
    pthread_mutex_lock(&r.mutex);
    r.stopping = 1;
    pthread_cond_signal(&r.ready);
    pthread_mutex_unlock(&r.mutex);
    assert(pthread_join(thread, NULL) == 0);
    assert(r.used == 0 && !r.failed);
    queue_destroy(&r);
    puts("RX queue, worker drain, and argument tests passed");
    return 0;
}
