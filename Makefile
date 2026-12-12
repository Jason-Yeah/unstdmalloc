CC = cc
AR = ar

CPPFLAGS ?=
CFLAGS ?= -std=c11 -O2 -g -Wall -Wextra -Wpedantic
LDFLAGS ?=
LDLIBS ?=

.PHONY: all run test clean

all: libunstdlib.a libunstdlib.so demo

unstdlib.o: unstdlib.c unstdlib.h
	$(CC) $(CPPFLAGS) $(CFLAGS) -fPIC -c $< -o $@

libunstdlib.a: unstdlib.o
	$(AR) rcs $@ $^

libunstdlib.so: unstdlib.o
	$(CC) $(LDFLAGS) -shared -o $@ $^ $(LDLIBS)

demo: demo.c unstdlib.h libunstdlib.so
	$(CC) $(CPPFLAGS) $(CFLAGS) demo.c $(LDFLAGS) \
		-L. -Wl,-rpath,'$$ORIGIN' -o $@ -lunstdlib $(LDLIBS)

run: demo
	./demo

test_malloc: test_malloc.c unstdlib.h libunstdlib.a
	$(CC) $(CPPFLAGS) $(CFLAGS) test_malloc.c $(LDFLAGS) \
		./libunstdlib.a -o $@ $(LDLIBS)

test: test_malloc
	./test_malloc

clean:
	rm -f unstdlib.o libunstdlib.a libunstdlib.so demo test_malloc
