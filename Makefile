CC ?= cc
AR ?= ar
CFLAGS ?= -O2 -Wall -Wextra -std=c90 -pedantic
LDFLAGS ?=
SAMPLES = mag2bmp mag2mag maginfo
.PHONY: all test test-alloc sanitize clean

all: libmag.a libmag.so mag_test $(SAMPLES)

mag.o: mag.c mag.h
	$(CC) $(CFLAGS) -fPIC -c mag.c -o $@

libmag.a: mag.o
	$(AR) rcs $@ $^

libmag.so: mag.o
	$(CC) -shared $(LDFLAGS) -o $@ $^

mag_test: mag_test.c libmag.a
	$(CC) $(CFLAGS) $(LDFLAGS) -o $@ mag_test.c libmag.a

$(SAMPLES): %: samples/%.c samples/sample_path.c samples/sample_path.h libmag.a
	$(CC) $(CFLAGS) $(LDFLAGS) -o $@ samples/$@.c samples/sample_path.c libmag.a

test: mag_test
	./mag_test

test-alloc: mag_alloc_test
	./mag_alloc_test

mag_alloc_test: tests/alloc-failure.c mag.c mag.h
	$(CC) $(CFLAGS) $(LDFLAGS) -o $@ tests/alloc-failure.c mag.c -Wl,--wrap=malloc,--wrap=calloc,--wrap=free

sanitize:
	$(CC) -std=c90 -g -O1 -Wall -Wextra -fsanitize=address,undefined -fno-omit-frame-pointer mag.c mag_test.c -o mag_test_san
	./mag_test_san

clean:
	rm -f mag.o libmag.a libmag.so mag_test mag_test_san mag_alloc_test $(SAMPLES)
