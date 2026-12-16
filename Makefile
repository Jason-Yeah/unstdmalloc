CC = cc
AR = ar

CPPFLAGS ?=
CFLAGS ?= -std=c11 -O2 -g -Wall -Wextra -Wpedantic
LDFLAGS ?=
LDLIBS ?=

.PHONY: all run test test-debug clean

all: libunstdlib.a libunstdlib.so demo

unstdlib.o: unstdlib.c unstdlib.h
	$(CC) -pthread $(CPPFLAGS) $(CFLAGS) -fPIC -c $< -o $@

libunstdlib.a: unstdlib.o
	$(AR) rcs $@ $^

libunstdlib.so: unstdlib.o
	$(CC) -pthread $(LDFLAGS) -shared -o $@ $^ $(LDLIBS)

demo: demo.c unstdlib.h libunstdlib.so
	$(CC) -pthread $(CPPFLAGS) $(CFLAGS) demo.c $(LDFLAGS) \
		-L. -Wl,-rpath,'$$ORIGIN' -o $@ -lunstdlib $(LDLIBS)

run: demo
	./demo

test_malloc: test_malloc.c unstdlib.h libunstdlib.a
	$(CC) -pthread $(CPPFLAGS) $(CFLAGS) test_malloc.c $(LDFLAGS) \
		./libunstdlib.a -o $@ $(LDLIBS)

test_threads: test_threads.c unstdlib.h libunstdlib.a
	$(CC) -pthread $(CPPFLAGS) $(CFLAGS) test_threads.c $(LDFLAGS) \
		./libunstdlib.a -o $@ $(LDLIBS)

# White-box tests include unstdlib.c directly; do not link a second allocator.
test_bins: test_bins.c unstdlib.c unstdlib.h
	$(CC) -pthread $(CPPFLAGS) $(CFLAGS) test_bins.c $(LDFLAGS) -o $@ $(LDLIBS)

test: test_malloc test_threads test_bins
	./test_malloc
	./test_threads
	./test_bins

bench_malloc: bench_malloc.c unstdlib.h libunstdlib.a
	$(CC) -pthread $(CPPFLAGS) $(CFLAGS) bench_malloc.c $(LDFLAGS) \
		./libunstdlib.a -o $@ $(LDLIBS)

# Separate objects prevent reusing a normal build when heap checks are requested.
unstdlib_debug.o: unstdlib.c unstdlib.h
	$(CC) -pthread $(CPPFLAGS) $(CFLAGS) -DDEBUG_CHECK -UNDEBUG -fPIC -c $< -o $@

test_malloc_debug: test_malloc.c unstdlib.h unstdlib_debug.o
	$(CC) -pthread $(CPPFLAGS) $(CFLAGS) -DDEBUG_CHECK -UNDEBUG test_malloc.c \
		$(LDFLAGS) unstdlib_debug.o -o $@ $(LDLIBS)

test_threads_debug: test_threads.c unstdlib.h unstdlib_debug.o
	$(CC) -pthread $(CPPFLAGS) $(CFLAGS) -DDEBUG_CHECK -UNDEBUG test_threads.c \
		$(LDFLAGS) unstdlib_debug.o -o $@ $(LDLIBS)

test_bins_debug: test_bins.c unstdlib.c unstdlib.h
	$(CC) -pthread $(CPPFLAGS) $(CFLAGS) -DDEBUG_CHECK -UNDEBUG test_bins.c \
		$(LDFLAGS) -o $@ $(LDLIBS)

test-debug: test_malloc_debug test_threads_debug test_bins_debug
	./test_malloc_debug
	./test_threads_debug
	./test_bins_debug

clean:
	rm -f unstdlib.o libunstdlib.a libunstdlib.so demo test_malloc test_threads \
		unstdlib_debug.o test_malloc_debug test_threads_debug test_bins test_bins_debug bench_malloc
