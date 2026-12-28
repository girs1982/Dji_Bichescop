#define _POSIX_C_SOURCE 200809L
#include "droneid.h"
#include <libhackrf/hackrf.h>
#include <complex.h>
#include <errno.h>
#include <getopt.h>
#include <inttypes.h>
#include <math.h>
#include <pthread.h>
#include <signal.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#ifdef _WIN32
#include <fcntl.h>
#include <io.h>
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#endif

#define QUEUE_BLOCKS 16
#define BLOCK_BYTES 262144
struct options {
    const char *input, *format, *serial;
    double rate, seconds;
    uint64_t frequency;
    unsigned gain, lna;
    int legacy;
};
struct block {
    int8_t *data;
    size_t bytes;
    uint64_t epoch, frequency, sequence;
    double captured;
};
struct receiver {
    pthread_mutex_t mutex;
    pthread_cond_t ready;
    struct block blocks[QUEUE_BLOCKS];
    unsigned head, used;
    int accepting, stopping, failed;
    uint64_t epoch, frequency, sequence, dropped, valid_epoch, valid_sequence;
    uint64_t received, processed, packets;
    double valid_time;
    struct options *options;
};
static volatile sig_atomic_t interrupted;
static void on_signal(int sig) { (void)sig; interrupted = 1; }
static double now(void) {
    struct timespec t;
    clock_gettime(CLOCK_MONOTONIC, &t);
    return t.tv_sec + t.tv_nsec / 1e9;
}
static void pause_ms(long ms) {
    struct timespec t = {ms / 1000, (ms % 1000) * 1000000};
    while (nanosleep(&t, &t) && errno == EINTR && !interrupted) {}
}
static int number(const char *s, double *out) {
    char *end;
    errno = 0;
    *out = strtod(s, &end);
    return errno || end == s || *end || !isfinite(*out) ? -1 : 0;
}
static void usage(FILE *out) {
    fprintf(out, "Usage: droneid_rx [--input PATH --format cf32|cs8] [--sample-rate HZ]\n"
                 "       [--frequency HZ] [--seconds N] [--serial SERIAL]\n"
                 "       [--lna-gain 0..40] [--gain 0..62] [--legacy]\n"
                 "Defaults: 20e6 samples/s, LNA 16, VGA 20; live scans DJI channels.\n"
                 "cf32: native-endian interleaved float32 IQ; cs8: signed int8 IQ.\n");
}
static int parse_options(int argc, char **argv, struct options *o) {
    *o = (struct options){.rate = 20e6, .gain = 20, .lna = 16, .format = "cf32"};
    static const struct option opts[] = {
        {"input", required_argument, 0, 'i'}, {"format", required_argument, 0, 'F'},
        {"sample-rate", required_argument, 0, 's'}, {"frequency", required_argument, 0, 'f'},
        {"seconds", required_argument, 0, 't'}, {"serial", required_argument, 0, 'S'},
        {"lna-gain", required_argument, 0, 'n'}, {"gain", required_argument, 0, 'g'},
        {"legacy", no_argument, 0, 'l'}, {"help", no_argument, 0, 'h'}, {0,0,0,0}
    };
    int c;
    while ((c = getopt_long(argc, argv, "i:F:s:f:t:S:n:g:lh", opts, NULL)) != -1) {
        double v = 0;
        if (strchr("sftng", c) && (number(optarg, &v) || v < 0)) return -1;
        switch (c) {
        case 'i': o->input = optarg; break;
        case 'F': o->format = optarg; break;
        case 'S': o->serial = optarg; break;
        case 's': o->rate = v; break;
        case 'f': if (v < 1000000 || v > 6000000000.0 || floor(v) != v) return -1;
                  o->frequency = (uint64_t)v; break;
        case 't': if (v <= 0 || v > 86400) return -1; o->seconds = v; break;
        case 'g': if (v > 62 || fmod(v, 2)) return -1; o->gain = (unsigned)v; break;
        case 'n': if (v > 40 || fmod(v, 8)) return -1; o->lna = (unsigned)v; break;
        case 'l': o->legacy = 1; break;
        case 'h': usage(stdout); return 1;
        default: return -1;
        }
    }
    if (optind != argc || o->rate < 15360000 || o->rate > (o->input ? 200e6 : 20e6) ||
        (strcmp(o->format, "cf32") && strcmp(o->format, "cs8"))) return -1;
    return 0;
}
static int queue_init(struct receiver *r) {
    if (pthread_mutex_init(&r->mutex, NULL)) return -1;
    if (pthread_cond_init(&r->ready, NULL)) { pthread_mutex_destroy(&r->mutex); return -1; }
    for (unsigned i = 0; i < QUEUE_BLOCKS; ++i) {
        r->blocks[i].data = malloc(BLOCK_BYTES);
        if (!r->blocks[i].data) {
            while (i) free(r->blocks[--i].data);
            pthread_cond_destroy(&r->ready); pthread_mutex_destroy(&r->mutex); return -1;
        }
    }
    return 0;
}
static void queue_destroy(struct receiver *r) {
    for (unsigned i = 0; i < QUEUE_BLOCKS; ++i) free(r->blocks[i].data);
    pthread_cond_destroy(&r->ready);
    pthread_mutex_destroy(&r->mutex);
}
static int rx_callback(hackrf_transfer *transfer) {
    struct receiver *r = transfer->rx_ctx;
    pthread_mutex_lock(&r->mutex);
    if (!r->accepting || r->stopping) { pthread_mutex_unlock(&r->mutex); return 0; }
    uint64_t sequence = r->sequence++;
    if (transfer->valid_length > 0) r->received += (uint64_t)transfer->valid_length / 2;
    if (transfer->valid_length <= 0 || transfer->valid_length > BLOCK_BYTES ||
        transfer->valid_length % 2) {
        r->failed = 1;
    } else if (r->used == QUEUE_BLOCKS) {
        ++r->dropped;
    } else {
        struct block *b = &r->blocks[(r->head + r->used) % QUEUE_BLOCKS];
        b->bytes = (size_t)transfer->valid_length;
        memcpy(b->data, transfer->buffer, b->bytes);
        b->epoch = r->epoch; b->frequency = r->frequency; b->sequence = sequence;
        b->captured = now();
        ++r->used;
        pthread_cond_signal(&r->ready);
    }
    pthread_mutex_unlock(&r->mutex);
    return 0;
}
static void convert(float complex *out, const int8_t *in, size_t count) {
    for (size_t i = 0; i < count; ++i) out[i] = in[2*i] / 128.0f + I * (in[2*i+1] / 128.0f);
}
static void *worker(void *arg) {
    struct receiver *r = arg;
    size_t overlap = (size_t)(r->options->rate * .002), tail = 0;
    float complex *samples = malloc((BLOCK_BYTES / 2 + overlap) * sizeof(*samples));
    int8_t *raw = malloc(BLOCK_BYTES);
    droneid_decoder *d = droneid_create(r->options->rate, r->options->legacy);
    uint64_t epoch = UINT64_MAX, sequence = UINT64_MAX;
    double report_at = 0;
    if (!samples || !raw || !d) goto fail;
    for (;;) {
        pthread_mutex_lock(&r->mutex);
        while (!r->used && !r->stopping) pthread_cond_wait(&r->ready, &r->mutex);
        if (!r->used && r->stopping) { pthread_mutex_unlock(&r->mutex); break; }
        struct block b = r->blocks[r->head];
        memcpy(raw, b.data, b.bytes);
        r->head = (r->head + 1) % QUEUE_BLOCKS; --r->used;
        pthread_mutex_unlock(&r->mutex);
        if (b.epoch != epoch || b.sequence != sequence + 1) tail = 0;
        epoch = b.epoch; sequence = b.sequence;
        size_t n = b.bytes / 2;
        convert(samples + tail, raw, n);
        int valid = droneid_process(d, samples, tail + n, b.frequency);
        if (valid < 0) goto fail;
        r->processed += n;
        r->packets += (unsigned)valid;
        if (b.captured >= report_at) {
            report_at = b.captured + 1;
            pthread_mutex_lock(&r->mutex);
            uint64_t lost = r->dropped;
            pthread_mutex_unlock(&r->mutex);
            fprintf(stderr, "RX %.3f MHz | IQ: %" PRIu64 " | Candidates: %" PRIu64
                    " | CRC OK: %" PRIu64 " | Dropped: %" PRIu64 "\n",
                    b.frequency / 1e6, r->processed, droneid_get_stats(d).candidates, r->packets, lost);
        }
        if (valid) {
            pthread_mutex_lock(&r->mutex);
            if (r->epoch == b.epoch) {
                r->valid_epoch = b.epoch; r->valid_time = b.captured;
                ++r->valid_sequence;
            }
            pthread_mutex_unlock(&r->mutex);
        }
        /* Stateless DSP: retain exactly 2 ms, never across epoch or dropped block. */
        size_t total = tail + n;
        tail = total < overlap ? total : overlap;
        memmove(samples, samples + total - tail, tail * sizeof(*samples));
    }
    goto done;
fail:
    pthread_mutex_lock(&r->mutex); r->failed = 1; pthread_mutex_unlock(&r->mutex);
done:
    droneid_destroy(d); free(raw); free(samples); return NULL;
}
static int offline(struct options *o) {
    FILE *f = !strcmp(o->input, "-") ? stdin : fopen(o->input, "rb");
    if (!f) { perror(o->input); return 1; }
    size_t overlap = (size_t)(o->rate * .002), tail = 0;
    size_t frame = !strcmp(o->format, "cs8") ? 2 : sizeof(float complex);
    size_t capacity = BLOCK_BYTES / 2;
    unsigned char *raw = malloc(capacity * frame);
    float complex *samples = malloc((capacity + overlap) * sizeof(*samples));
    droneid_decoder *d = droneid_create(o->rate, o->legacy);
    int status = 0;
    uint64_t consumed = 0, limit = o->seconds ? (uint64_t)(o->seconds * o->rate) : UINT64_MAX;
    if (!raw || !samples || !d) { status = 1; goto done; }
    while (!interrupted && consumed < limit) {
        size_t want = limit - consumed < capacity ? (size_t)(limit - consumed) : capacity;
        size_t bytes = fread(raw, 1, want * frame, f);
        if (bytes % frame) { fprintf(stderr, "Truncated IQ sample\n"); status = 1; break; }
        size_t n = bytes / frame;
        if (!n) { if (ferror(f)) { perror("read IQ"); status = 1; } break; }
        if (frame == 2) convert(samples + tail, (int8_t *)raw, n);
        else memcpy(samples + tail, raw, n * sizeof(*samples));
        for (size_t i = tail; i < tail + n; ++i) {
            if (!isfinite(crealf(samples[i])) || !isfinite(cimagf(samples[i]))) {
                fprintf(stderr, "Non-finite IQ sample\n"); status = 1; goto done;
            }
        }
        if (droneid_process(d, samples, tail + n, o->frequency) < 0) { status = 1; break; }
        size_t total = tail + n;
        tail = total < overlap ? total : overlap;
        memmove(samples, samples + total - tail, tail * sizeof(*samples));
        consumed += n;
    }
done:
    if (d) {
        droneid_stats stats = droneid_get_stats(d);
        fprintf(stderr, "Offline samples: %" PRIu64 ", candidates: %" PRIu64
                ", CRC-valid packets: %" PRIu64 ", CRC failures: %" PRIu64 "\n",
                consumed, stats.candidates, stats.packets, stats.crc_failures);
    }
    droneid_destroy(d); free(raw); free(samples);
    if (f != stdin && fclose(f)) { perror("close IQ"); status = 1; }
    return status;
}
static int check(int result, const char *operation) {
    if (result == HACKRF_SUCCESS) return 0;
    fprintf(stderr, "%s: %s (%d)\n", operation, hackrf_error_name(result), result);
    return -1;
}
static const uint64_t frequencies[] = {
    2414500000ULL,2429502441ULL,2434500000ULL,2444500000ULL,2459500000ULL,2474500000ULL,
    5721500000ULL,5731500000ULL,5741500000ULL,5756500000ULL,5761500000ULL,5771500000ULL,
    5786500000ULL,5801500000ULL,5816500000ULL,5831500000ULL
};
static int live(struct options *o) {
    hackrf_device *device = NULL;
    struct receiver r = {.options = o};
    pthread_t thread;
    int status = 1, initialized = 0, queued = 0, threaded = 0, streaming = 0;
    if (check(hackrf_init(), "hackrf_init")) goto done;
    initialized = 1;
    if (check(o->serial ? hackrf_open_by_serial(o->serial, &device) : hackrf_open(&device), "hackrf_open")) goto done;
    if (check(hackrf_set_amp_enable(device, 0), "disable RF amp") ||
        check(hackrf_set_antenna_enable(device, 0), "disable antenna power") ||
        check(hackrf_set_sample_rate(device, o->rate), "sample rate") ||
        check(hackrf_set_baseband_filter_bandwidth(device, 15000000), "baseband filter") ||
        check(hackrf_set_lna_gain(device, o->lna), "LNA gain") ||
        check(hackrf_set_vga_gain(device, o->gain), "VGA gain")) goto done;
    if (queue_init(&r)) { fprintf(stderr, "RX queue allocation failed\n"); goto done; }
    queued = 1;
    r.frequency = o->frequency ? o->frequency : frequencies[0]; r.epoch = 1;
    if (check(hackrf_set_freq(device, r.frequency), "frequency")) goto done;
    fprintf(stderr, "RX frequency %" PRIu64 " at %.0f samples/s\n", r.frequency, o->rate);
    if (pthread_create(&thread, NULL, worker, &r)) { fprintf(stderr, "Worker creation failed\n"); goto done; }
    threaded = 1;
    if (check(hackrf_start_rx(device, rx_callback, &r), "start RX")) goto done;
    streaming = 1;
    double started = now(), deadline = started + 1.3, last_valid = started;
    uint64_t seen = 0;
    size_t index = 0;
    int locked = 0;
    pthread_mutex_lock(&r.mutex); r.accepting = 1; pthread_mutex_unlock(&r.mutex);
    status = 0;
#ifdef _WIN32
    HANDLE parent_pipe = getenv("BICH_PIPE_STOP") ? GetStdHandle(STD_INPUT_HANDLE) : NULL;
#endif
    while (!interrupted && (!o->seconds || now() - started < o->seconds)) {
#ifdef _WIN32
        DWORD available;
        if (parent_pipe && !PeekNamedPipe(parent_pipe,NULL,0,NULL,&available,NULL)) break;
#endif
        double t = now();
        pthread_mutex_lock(&r.mutex);
        int failed = r.failed;
        if (r.valid_sequence != seen) {
            seen = r.valid_sequence;
            if (r.valid_epoch == r.epoch && (locked || t <= deadline)) {
                last_valid = r.valid_time;
                if (!locked) fprintf(stderr, "Locked frequency %" PRIu64 "\n", r.frequency);
                locked = 1;
            }
        }
        pthread_mutex_unlock(&r.mutex);
        if (failed || hackrf_is_streaming(device) != HACKRF_TRUE) {
            fprintf(stderr, "RX stream or decoder failed\n"); status = 1; break;
        }
        if (!o->frequency && ((!locked && t >= deadline) || (locked && t - last_valid >= 14))) {
            locked = 0; index = (index + 1) % (sizeof frequencies / sizeof *frequencies);
            pthread_mutex_lock(&r.mutex);
            r.accepting = 0; r.used = 0; r.head = 0; ++r.epoch;
            r.frequency = frequencies[index];
            pthread_mutex_unlock(&r.mutex);
            if (check(hackrf_set_freq(device, frequencies[index]), "retune")) { status = 1; break; }
            fprintf(stderr, "RX frequency %" PRIu64 " epoch %" PRIu64 "\n", frequencies[index], r.epoch);
            /* Drain in-flight USB buffers without stopping or reopening RX. */
            pause_ms(100);
            pthread_mutex_lock(&r.mutex); r.accepting = 1; pthread_mutex_unlock(&r.mutex);
            deadline = now() + 1.3;
        }
        pause_ms(10);
    }
done:
    if (queued) {
        pthread_mutex_lock(&r.mutex); r.accepting = 0; pthread_mutex_unlock(&r.mutex);
    }
    if (streaming && check(hackrf_stop_rx(device), "stop RX")) status = 1;
    if (threaded) {
        pthread_mutex_lock(&r.mutex); r.stopping = 1; pthread_cond_broadcast(&r.ready); pthread_mutex_unlock(&r.mutex);
        pthread_join(thread, NULL);
        if (r.failed) status = 1;
    }
    if (queued) {
        fprintf(stderr, "RX samples: %" PRIu64 ", processed: %" PRIu64 ", CRC-valid packets: %" PRIu64 "\n",
                r.received, r.processed, r.packets);
        fprintf(stderr, "RX dropped blocks: %" PRIu64 "\n", r.dropped);
        queue_destroy(&r);
    }
    if (device && check(hackrf_close(device), "hackrf_close")) status = 1;
    if (initialized && check(hackrf_exit(), "hackrf_exit")) status = 1;
    return status;
}
int main(int argc, char **argv) {
#ifdef _WIN32
    /* UCRT lacks line buffering; deliver JSON immediately even over a pipe. */
    setvbuf(stdout, NULL, _IONBF, 0);
#else
    setvbuf(stdout, NULL, _IOLBF, 0);
#endif
    struct options o;
    int result = parse_options(argc, argv, &o);
    if (result) { if (result < 0) usage(stderr); return result < 0 ? 2 : 0; }
#ifdef _WIN32
    /* Ctrl-Z and CRLF are ordinary bytes in interleaved IQ. */
    if (o.input && !strcmp(o.input, "-") && _setmode(_fileno(stdin), _O_BINARY) == -1) {
        perror("binary stdin"); return 1;
    }
    signal(SIGINT, on_signal);
    signal(SIGBREAK, on_signal);
    signal(SIGTERM, on_signal);
#else
    struct sigaction action = {.sa_handler = on_signal};
    sigemptyset(&action.sa_mask);
    sigaction(SIGINT, &action, NULL); sigaction(SIGTERM, &action, NULL);
#endif
    return o.input ? offline(&o) : live(&o);
}
