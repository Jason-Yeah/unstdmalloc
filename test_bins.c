/* White-box test: include the implementation to inspect private bin state.
 * Do not link this executable with another copy of unstdlib.o. */
#include "unstdlib.c"

#include <stdio.h>
#include <string.h>
#include <sys/wait.h>

#define CHECK(expr) do { if (!(expr)) { \
    fprintf(stderr, "%s:%d: check failed: %s\n", __FILE__, __LINE__, #expr); \
    abort(); \
} } while (0)

/* Tests are single-threaded; explicitly lock around private heap inspection. */
static void verify_heap(void)
{
    CHECK(pthread_mutex_lock(&heap_mtx) == 0);
    check_heap();
    CHECK(pthread_mutex_unlock(&heap_mtx) == 0);
}

static size_t occurrences(Block* target)
{
    size_t count = 0;
    for (size_t i = 0; i < BIN_COUNT; ++i)
        for (Block* b = bins[i]; b != NULL; b = b->free_next)
            if (b == target) ++count;
    return count;
}

static void test_bin_helpers(void)
{
    CHECK(pthread_mutex_lock(&heap_mtx) == 0);
    for (size_t i = 0, limit = 64; i < BIN_COUNT - 1; ++i, limit *= 2)
    {
        CHECK(bin_index(limit) == i);
        CHECK(bin_index(limit + 1) == i + 1);
    }
    CHECK(bin_index(1) == 0);
    CHECK(bin_index(SIZE_MAX) == BIN_COUNT - 1);

    Block a = {.size = 64, .is_free = 1};
    Block b = {.size = 64, .is_free = 1};
    Block c = {.size = 64, .is_free = 1};
    bin_insert(&a);
    bin_insert(&b);
    bin_insert(&c); /* c <-> b <-> a */
    CHECK(bins[0] == &c && c.free_next == &b && b.free_next == &a);
    bin_remove(&b); /* middle */
    CHECK(c.free_next == &a && a.free_prev == &c);
    CHECK(b.free_prev == NULL && b.free_next == NULL);
    bin_remove(&a); /* tail */
    CHECK(c.free_next == NULL);
    bin_insert(&a);
    bin_remove(&a); /* head */
    CHECK(bins[0] == &c && c.free_prev == NULL);
    bin_remove(&c); /* sole node */
    CHECK(bins[0] == NULL);
    CHECK(pthread_mutex_unlock(&heap_mtx) == 0);
}

static void test_search(void)
{
    /* All three blocks are in the same class; the head is too small. */
    void* large = Malloc(240);
    void* g1 = Malloc(16);
    void* small = Malloc(144);
    void* g2 = Malloc(16);
    CHECK(large && g1 && small && g2);
    Free(large);
    Free(small);
    void* chosen = Malloc(224);
    CHECK(chosen == large);
    verify_heap();
    Free(chosen);
    Free(g1);
    Free(g2);

    /* Only one merged free region remains: search a larger class and split. */
    void* reused = Malloc(16);
    CHECK(reused == large);
    verify_heap();
    Free(reused);
}

static void test_split(void)
{
    void* p = Malloc(1024);
    void* guard = Malloc(16);
    CHECK(p && guard);
    Free(p);
    void* a = Malloc(128);
    CHECK(a == p);
    CHECK(pthread_mutex_lock(&heap_mtx) == 0);
    Block* used = ptr_to_block(a);
    CHECK(used->size == 128 && occurrences(used) == 0);
    Block* rest = used->next;
    CHECK(rest->is_free && rest->size == 1024 - 128 - HEADER_SIZE);
    CHECK(occurrences(rest) == 1);
    CHECK(pthread_mutex_unlock(&heap_mtx) == 0);
    verify_heap();
    Free(a);
    Free(guard);
}

static void test_no_split(void)
{
    void* p = Malloc(128);
    void* guard = Malloc(16);
    CHECK(p && guard);
    Free(p);
    void* q = Malloc(112);
    CHECK(q == p);
    CHECK(ptr_to_block(q)->size == 128);
    CHECK(ptr_to_block(q)->next == ptr_to_block(guard));
    verify_heap();
    Free(q);
    Free(guard);
}

static void coalesce(int direction)
{
    void* a = Malloc(128);
    void* b = Malloc(128);
    void* c = Malloc(128);
    unsigned char* guard = Malloc(32);
    CHECK(a && b && c && guard);
    memset(guard, 0x5a, 32);
    CHECK(adjacent(ptr_to_block(a), ptr_to_block(b)));
    CHECK(adjacent(ptr_to_block(b), ptr_to_block(c)));

    if (direction == 0) { Free(a); Free(b); Free(c); } /* left */
    else if (direction == 1) { Free(c); Free(b); Free(a); } /* right */
    else { Free(a); Free(c); Free(b); } /* both */

    CHECK(pthread_mutex_lock(&heap_mtx) == 0);
    Block* merged = ptr_to_block(a);
    CHECK(merged->size == 384 + 2 * HEADER_SIZE);
    CHECK(occurrences(merged) == 1);
    CHECK(bins[bin_index(merged->size)] == merged);
    CHECK(pthread_mutex_unlock(&heap_mtx) == 0);
    verify_heap();
    for (size_t i = 0; i < 32; ++i) CHECK(guard[i] == 0x5a);
    void* reused = Malloc(384 + 2 * HEADER_SIZE);
    CHECK(reused == a);
    Free(reused);
    Free(guard);
}

static void test_left(void) { coalesce(0); }
static void test_right(void) { coalesce(1); }
static void test_both(void) { coalesce(2); }

static void test_mapped(void)
{
    void* small = Malloc(64);
    unsigned char* large = Malloc(MMAP_THRESHOLD);
    CHECK(small && large);
    CHECK(ptr_to_block(large)->is_mapped == 1);
    CHECK(pthread_mutex_lock(&heap_mtx) == 0);
    CHECK(occurrences(ptr_to_block(large)) == 0);
    CHECK(head == tail && head == ptr_to_block(small));
    CHECK(pthread_mutex_unlock(&heap_mtx) == 0);
    large[0] = 0x12;
    large[MMAP_THRESHOLD - 1] = 0x34;
    CHECK(large[0] == 0x12 && large[MMAP_THRESHOLD - 1] == 0x34);
    Free(large);
    verify_heap();
    Free(small);
}

int main(void)
{
    void (*tests[])(void) = {
        test_bin_helpers, test_search, test_split, test_no_split,
        test_left, test_right, test_both, test_mapped
    };
    const char* names[] = {
        "classification and insert/remove", "same-bin scan and larger-bin fallback",
        "split and remainder registration", "unsplittable remainder",
        "left coalescing", "right coalescing", "two-sided coalescing",
        "mmap isolation"
    };
    /* Fork before starting any threads. Each child has a fresh allocator state. */
    for (size_t i = 0; i < sizeof(tests) / sizeof(tests[0]); ++i)
    {
        pid_t child = fork();
        CHECK(child >= 0);
        if (child == 0)
        {
            tests[i]();
            _exit(0);
        }
        int status;
        CHECK(waitpid(child, &status, 0) == child);
        CHECK(WIFEXITED(status) && WEXITSTATUS(status) == 0);
        printf("PASS: %s\n", names[i]);
    }
    puts("All 8 bin test scenarios passed.");
    return 0;
}
