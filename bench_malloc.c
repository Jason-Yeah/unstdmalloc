#define _POSIX_C_SOURCE 200809L
#include "unstdlib.h"
#include <pthread.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <time.h>

#define CHECK(x) do { if (!(x)) abort(); } while (0)
enum { SLOTS = 32, TOTAL = 400000 };
static pthread_barrier_t start;
typedef struct { unsigned id; size_t steps; int mapped; } Arg;

static void* worker(void* p)
{
    Arg* a = p;
    unsigned char* ptrs[SLOTS] = {0};
    size_t sizes[SLOTS] = {0};
    uint32_t state = a->id + 42;
    unsigned char tag = (unsigned char)(a->id + 1);
    int rc = pthread_barrier_wait(&start);
    CHECK(rc == 0 || rc == PTHREAD_BARRIER_SERIAL_THREAD);

    for (size_t i = 0; i < a->steps; ++i)
    {
        state = state * 1664525u + 1013904223u;
        size_t slot = (state >> 16) % SLOTS;
        if (ptrs[slot])
        {
            CHECK(ptrs[slot][0] == tag);
            CHECK(ptrs[slot][sizes[slot] - 1] == tag);
            Free(ptrs[slot]);
            ptrs[slot] = NULL;
        }
        else
        {
            size_t n = a->mapped ? 128 * 1024 + (state >> 8) % 4096
                                : 16 + (state >> 8) % 1024;
            ptrs[slot] = Malloc(n);
            CHECK(ptrs[slot] != NULL);
            CHECK((uintptr_t)ptrs[slot] % 16 == 0);
            sizes[slot] = n;
            /* Touch endpoints only; do not benchmark full payload writes. */
            ptrs[slot][0] = tag;
            ptrs[slot][n - 1] = tag;
        }
    }

    for (size_t i = 0; i < SLOTS; ++i)
    {
        if (ptrs[i])
        {
            CHECK(ptrs[i][0] == tag);
            CHECK(ptrs[i][sizes[i] - 1] == tag);
            Free(ptrs[i]);
        }
    }
    return NULL;
}

int main(int argc, char** argv)
{
    if (argc != 3)
    {
        fprintf(stderr, "Usage: %s <threads: 1..8> <mapped: 0|1>\n", argv[0]);
        return 1;
    }
    int n = atoi(argv[1]);
    int mapped = atoi(argv[2]);
    CHECK(n >= 1 && n <= 8);
    CHECK(mapped == 0 || mapped == 1);
    pthread_t threads[8];
    Arg args[8];
    size_t total = mapped ? TOTAL / 10 : TOTAL;
    CHECK(pthread_barrier_init(&start, NULL, (unsigned)n + 1) == 0);

    for (int i = 0; i < n; ++i)
    {
        args[i] = (Arg){(unsigned)i, total / (size_t)n, mapped};
        CHECK(pthread_create(&threads[i], NULL, worker, &args[i]) == 0);
    }

    struct timespec before, after;
    CHECK(clock_gettime(CLOCK_MONOTONIC, &before) == 0);
    int rc = pthread_barrier_wait(&start);
    CHECK(rc == 0 || rc == PTHREAD_BARRIER_SERIAL_THREAD);
    for (int i = 0; i < n; ++i)
        CHECK(pthread_join(threads[i], NULL) == 0);
    CHECK(clock_gettime(CLOCK_MONOTONIC, &after) == 0);

    double seconds = after.tv_sec - before.tv_sec
                   + (after.tv_nsec - before.tv_nsec) / 1e9;
    CHECK(pthread_barrier_destroy(&start) == 0);
    /* Cleanup frees are timed but excluded from the operation numerator. */
    size_t operations = (total / (size_t)n) * (size_t)n;
    printf("%s,%d,%.6f,%.0f\n", mapped ? "mapped" : "heap", n,
           seconds, operations / seconds);
    return 0;
}
