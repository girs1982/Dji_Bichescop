.PHONY: all test run
PKGS = gtk+-3.0 webkit2gtk-4.1 json-glib-1.0
CFLAGS += -O2 -Wall -Wextra -std=c11
all: droneid pluto
	$(MAKE) -C ../native all

droneid: app.c generate.c tx_time.c
	$(CC) $(CFLAGS) $^ -o $@ $(shell pkg-config --cflags --libs $(PKGS)) -lfftw3f -lm

TURBO = ../native/empty.c ../native/third_party/turbofec/src/turbo_dec.c ../native/third_party/turbofec/src/turbo_enc.c ../native/third_party/turbofec/src/turbo_rate_match.c
TFLAGS = -DHAVE_SSE3 -DHAVE_SSE4_1 -msse4.1 -I../native/third_party/turbofec/include
pluto: pluto.c tx_time.c ../native/dsp.c ../native/droneid.h $(TURBO)
	$(CC) $(CFLAGS) $(TFLAGS) pluto.c tx_time.c ../native/dsp.c $(TURBO) -o $@ -lad9361 -liio -lfftw3f -lm

test: all
	$(CC) $(CFLAGS) test_position.c generate.c tx_time.c -o test_position $(shell pkg-config --cflags --libs $(PKGS)) -lfftw3f -lm
	./test_position
	$(CC) $(CFLAGS) test_tx_time.c tx_time.c -o test_tx_time
	./test_tx_time
	$(CC) $(CFLAGS) test_gui.c generate.c -o test_gui -lfftw3f -lm
	$(CC) $(CFLAGS) -DPLUTO_TEST $(TFLAGS) test_pluto.c pluto.c ../native/dsp.c $(TURBO) -o test_pluto -lfftw3f -lm
	./test_gui | ./test_pluto
	./test_gui | ../native/droneid_rx --input - --sample-rate 15360000 --format cs8 | grep -q '"longitude":-1.00000000,"latitude":1.00000000.*"device_type":68.*"crc_valid":true'

run: all
	./droneid
