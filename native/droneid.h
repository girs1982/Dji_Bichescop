#ifndef DRONEID_H
#define DRONEID_H
#include <complex.h>
#include <stddef.h>
#include <stdint.h>
typedef struct droneid_decoder droneid_decoder;
typedef struct { uint64_t candidates, packets, crc_failures; } droneid_stats;
droneid_decoder *droneid_create(double sample_rate,int legacy);
void droneid_destroy(droneid_decoder *decoder);
/* Caller supplies >=2ms overlap; last 32 full payloads + frequency deduplicated
 * for at most 1s of input, allowing unchanged live payloads to renew locks.
 * frequency is capture tuning frequency (Hz). Return newly emitted valid packets,
 * excluding repeats, or -1 on error.
 * No turbo correction: upstream hard systematic-bit extraction only. */
int droneid_process(droneid_decoder *,const float complex *,size_t,uint64_t);
/* Input centered, 15.36MS/s burst with ~45us margins; outputs valid JSON. */
int droneid_decode_packet(droneid_decoder *,const float complex *,size_t);
droneid_stats droneid_get_stats(const droneid_decoder *);
#endif
