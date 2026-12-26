CC ?= cc
CPPFLAGS += $(shell pkg-config --cflags libhackrf 2>/dev/null)
CFLAGS ?= -O3 -g
CFLAGS += -std=c11 -Wall -Wextra -Wpedantic
LDLIBS += -lhackrf -lfftw3f -lm -pthread
DSP_SOURCES ?= dsp.c empty.c third_party/turbofec/src/turbo_dec.c third_party/turbofec/src/turbo_enc.c third_party/turbofec/src/turbo_rate_match.c
CFLAGS += -DHAVE_SSE3 -DHAVE_SSE4_1 -msse4.1 -Ithird_party/turbofec/include

.PHONY: all test clean sanitize
all: droneid_rx

droneid_rx: main.c droneid.h $(DSP_SOURCES)
	$(CC) $(CPPFLAGS) $(CFLAGS) $(LDFLAGS) -o $@ main.c $(DSP_SOURCES) $(LDLIBS)

test_rx: test_rx.c main.c droneid.h $(DSP_SOURCES)
	$(CC) $(CPPFLAGS) $(CFLAGS) $(LDFLAGS) -o $@ test_rx.c $(DSP_SOURCES) $(LDLIBS)

test_dsp: test_dsp.c droneid.h $(DSP_SOURCES)
	$(CC) $(CPPFLAGS) $(CFLAGS) $(LDFLAGS) -o $@ test_dsp.c $(DSP_SOURCES) $(LDLIBS)

test_empty: test_empty.c droneid.h $(DSP_SOURCES)
	$(CC) $(CPPFLAGS) $(CFLAGS) $(LDFLAGS) -o $@ test_empty.c $(DSP_SOURCES) $(LDLIBS)

test: test_rx test_dsp test_empty
	./test_rx
	./test_dsp ../samples/mini2_sm 50e6
	./test_dsp ../samples/mavic_air_2 50e6
	@if test -f ../tests/1001_empty.cs8; then ./test_empty; else echo 'SKIP: optional tests/1001_empty.cs8'; fi

sanitize:
	$(MAKE) clean
	$(MAKE) CFLAGS='-O1 -g -std=c11 -Wall -Wextra -Wpedantic -fsanitize=address,undefined -fno-omit-frame-pointer' LDFLAGS='-fsanitize=address,undefined' all test

clean:
	rm -f droneid_rx test_rx test_dsp test_empty
