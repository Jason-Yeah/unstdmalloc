#include "unstdlib.h"

#include <pthread.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* Checks remain enabled even when compiled with -DNDEBUG. */
#define CHECK(expr) do { if (!(expr)) abort(); } while (0)

enum { THREADS = 6, SLOTS = 24, STEPS = 3000 };

typedef struct
{
    unsigned char* ptrs[SLOTS];
    size_t sizes[SLOTS];
    uint32_t state;
    unsigned char pattern;
} Worker;

static void verify(const Worker* worker, size_t slot)
{
    for (size_t i = 0; i < worker->sizes[slot]; ++i)
        CHECK(worker->ptrs[slot][i] == worker->pattern);
}

static void* run_worker(void* arg)
{
    Worker* worker = arg;

    CHECK(Malloc(0) == NULL);
    CHECK(Malloc(SIZE_MAX) == NULL);
    Free(NULL);

    /* Allocated by main, checked and freed by this worker. */
    verify(worker, 0);
    Free(worker->ptrs[0]);
    worker->ptrs[0] = NULL;
    worker->sizes[0] = 0;

    for (int step = 0; step < STEPS; ++step)
    {
        worker->state = worker->state * 1664525u + 1013904223u;
        size_t slot = (worker->state >> 16) % SLOTS;

        if (worker->ptrs[slot] != NULL)
        {
            verify(worker, slot);
            Free(worker->ptrs[slot]);
            worker->ptrs[slot] = NULL;
            worker->sizes[slot] = 0;
        }
        else
        {
            size_t size = 1 + (worker->state >> 8) % 4096;
            if (step % 97 == 0) size += 128 * 1024;

            unsigned char* ptr = Malloc(size);
            CHECK(ptr != NULL);
            CHECK((uintptr_t)ptr % 16 == 0);
            memset(ptr, worker->pattern, size);
            worker->ptrs[slot] = ptr;
            worker->sizes[slot] = size;
        }

        /* Keep checking live allocations while other threads allocate/free. */
        verify(worker, (slot + 1) % SLOTS);
    }

    /* Leave live blocks for main to check/free after pthread_join. */
    return NULL;
}

int main(void)
{
    pthread_t threads[THREADS];
    Worker workers[THREADS] = {0};

    /* Initialize everything before starting any worker. */
    for (size_t i = 0; i < THREADS; ++i)
    {
        workers[i].state = (uint32_t)i + 42;
        workers[i].pattern = (unsigned char)(i + 1);
        workers[i].sizes[0] = 128;
        workers[i].ptrs[0] = Malloc(128);
        CHECK(workers[i].ptrs[0] != NULL);
        memset(workers[i].ptrs[0], workers[i].pattern, 128);
    }

    for (size_t i = 0; i < THREADS; ++i)
        CHECK(pthread_create(&threads[i], NULL, run_worker, &workers[i]) == 0);

    for (size_t i = 0; i < THREADS; ++i)
        CHECK(pthread_join(threads[i], NULL) == 0);

    /* pthread_join synchronizes ownership transfer back to main. */
    for (size_t i = 0; i < THREADS; ++i)
    {
        for (size_t slot = 0; slot < SLOTS; ++slot)
        {
            verify(&workers[i], slot);
            Free(workers[i].ptrs[slot]);
        }
    }

    puts("Thread tests passed (6 threads, 18000 operations, cross-thread frees).");
    return 0;
}
