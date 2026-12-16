/* glibc: sbrk */
#define _DEFAULT_SOURCE

#include "unstdlib.h"

/* SIZE_MAX */
#include <stdint.h>

#include <unistd.h>
#include <sys/mman.h>
#include <assert.h>

/* thread */
#include <pthread.h>
#include <stdlib.h> /* abort */

#define ALIGNMENT ((size_t)16)
#define MMAP_THRESHOLD ((size_t)128 * 1024)

#define ALIGN_UP16(size) \
    (((size_t)(size) + ALIGNMENT - 1) & ~(ALIGNMENT - 1))

typedef struct Block Block;

struct Block
{
    size_t size;
    Block* prev;
    Block* next;
    int is_free;    // 1 free 0 alloced
    int is_mapped;  // 1 mapp 0 sbrk

    Block* free_prev;
    Block* free_next;
};

/* Round the block size up to the nearest multiple of 16. */
#define HEADER_SIZE ALIGN_UP16(sizeof(Block))

static Block *head = NULL;
static Block *tail = NULL;

/* Protect the heap list and block metadata. */
static pthread_mutex_t heap_mtx = PTHREAD_MUTEX_INITIALIZER;


#define BIN_COUNT 8

/* Access only while holding heap_mutex. */
static Block* bins[BIN_COUNT] = {0};

static size_t bin_index(size_t size)
{
    size_t index = 0;
    size_t limit = 64;

    while (index < BIN_COUNT - 1 && size > limit)
    {
        limit *= 2;
        ++ index;
    }

    return index;
}

static void bin_insert(Block* block)
{
    size_t index = bin_index(block->size);

    block->free_prev = NULL;
    block->free_next = bins[index];

    if (bins[index] != NULL) bins[index]->free_prev = block;

    bins[index] = block;
}

static void bin_remove(Block* block)
{
    size_t index = bin_index(block->size);
    if (block->free_prev != NULL)
            block->free_prev->free_next = block->free_next;
    else bins[index] = block->free_next;

    if (block->free_next != NULL) block->free_next->free_prev = block->free_prev;

    block->free_prev = NULL;
    block->free_next = NULL;
}


/**
 * Align the requested size upward.
 * Returns 1 on success, with the result written into the provided location; returns 0 on failure.
 * The `result` must point to a valid `size_t` variable.
 */
static int align_size(size_t size, size_t* result)
{
    if (size == 0) return 0;
    if (size > SIZE_MAX - (ALIGNMENT - 1)) return 0;

    size_t aligned = ALIGN_UP16(size);

    if (aligned > SIZE_MAX - HEADER_SIZE) return 0;

    *result = aligned;
    return 1;
}

/*
    [Block][head_padding][request space][tail_padding]
    |-----HEADER_SIZE---|---------size---------------|
    ↑                   ↑
    Block*              return address to user
*/

static void* block_to_ptr(Block* blk)
{
    return (unsigned char*)blk + HEADER_SIZE;
}

static Block* ptr_to_block(void* ptr)
{
    return (Block*)((unsigned char*)ptr -HEADER_SIZE);
}
/*
 * Version 1.0
 *
 **
 * First Fit: Returns the first free block with sufficient capacity.
 * `size` must be aligned; returns NULL if not found.
 *
static Block* find_free_block(size_t size)
{
    Block* block = head;
    while (block != NULL)
    {
        if (block->is_free && block->size >= size)  return block;
        block = block->next;
    }
    return NULL;
}
*/

/**
 * Verions 2.0
 *
 * Caller hold heap_mtx.
 * Returns a suitable free block without removing it from its bin.
 */
static Block* find_free_block(size_t size)
{
    size_t first = bin_index(size);
    size_t i;
    for (i = first; i < BIN_COUNT; ++ i)
    {
        Block* block = bins[i];

        while (block)
        {
            if (block->size >= size) return block;
            block = block->free_next;
        }
    }
    return NULL;
}


/**
 * `size` must passes align_size:
 * 16B align, and HEADER_SIZE + size dose not overflow.
 *
 * Success: return new block header
 * Failure: return NULL
 */
static Block* request_heap(size_t size)
{
    void* cur_brk = sbrk(0);
    if (cur_brk == (void*)-1)  return NULL;

    size_t padding = (ALIGNMENT - (uintptr_t)cur_brk % ALIGNMENT) % ALIGNMENT;

    size_t total = HEADER_SIZE + size;
    if (total > (size_t)INTPTR_MAX - padding)  return NULL;
    
    void* memory = sbrk((intptr_t)(total + padding));
    if (memory == (void*)-1) return NULL;

    Block* block = (Block*)((unsigned char*)memory + padding);

    block->size = size;
    block->prev = tail;
    block->next = NULL;
    block->is_free = 0;
    block->is_mapped = 0;
    block->free_prev = NULL;
    block->free_next = NULL;

    if (tail != NULL) tail->next = block;
    else head = block;

    tail = block;

    return block;
}

/**
 * `size` must be process via align_size.
 * Mapped blocks are managed independently and not added to the sbrk block linked list.
 */
static Block* request_mapped(size_t size)
{
    size_t total = HEADER_SIZE + size;
    void* memory = mmap(NULL, total, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS, -1, 0); // Private MMaping, process private
    if (memory == MAP_FAILED) return NULL;

    Block* block = (Block*)memory;
    block->size = size;
    block->prev = NULL;
    block->next = NULL;
    block->is_free = 0;
    block->is_mapped = 1;

    return block;
}

/**
 * block is a free block, where block->size >= size.
 * size has been aligned to 16B.
 */
static void split_block(Block* block, size_t size)
{
    // The remaining space must be large enough to accommodate at least: one new block + 16B of payload.
    if (block->size - size < HEADER_SIZE + ALIGNMENT) return;

    Block* rest = (Block*)((unsigned char*)block + HEADER_SIZE + size);
    rest->size = block->size - size - HEADER_SIZE;
    rest->prev = block;
    rest->next = block->next;
    rest->is_free = 1;
    rest->is_mapped = 0;
    rest->free_prev = NULL;
    rest->free_next = NULL;

    if (rest->next != NULL) rest->next->prev = rest;
    else tail = rest;

    block->next = rest;
    block->size = size;

    bin_insert(rest);
}

#ifdef DEBUG_CHECK

#ifdef NDEBUG
#error "DEBUG_CHECK requires assertions; do not define NDEBUG"
#endif

static void check_heap(void)
{
   assert((head == NULL) == (tail == NULL)); 

   Block* prev = NULL;
   Block* block;
   for (block = head; block != NULL; block = block->next)
   {
        assert((uintptr_t)block % ALIGNMENT == 0);
        assert(block->size >= ALIGNMENT);
        assert(block->size % ALIGNMENT == 0);

        assert(block->is_mapped == 0);
        assert(block->is_free == 0 || block->is_free == 1);

        assert(block->prev == prev);

        if (prev != NULL)
           {
               uintptr_t prev_end = (uintptr_t)prev + HEADER_SIZE + prev->size;

               assert(prev_end <= (uintptr_t)block);

               if (prev_end == (uintptr_t)block)
                   assert(!(prev->is_free && block->is_free));
           }

       prev = block;
   }
   assert(prev == tail);

   size_t heap_blocks = 0;
   size_t free_blocks = 0;

   for (Block* b = head; b != NULL; b = b->next)
   {
       ++heap_blocks;

       if (b->is_free)
           ++free_blocks;
       else
       {
           assert(b->free_prev == NULL);
           assert(b->free_next == NULL);
       }
   }

   size_t bin_blocks = 0;

   for (size_t i = 0; i < BIN_COUNT; ++i)
   {
   Block* previous = NULL;

   for (Block* b = bins[i]; b != NULL; b = b->free_next)
   {
       /* Also bounds traversal if a bin contains a cycle. */
       assert(bin_blocks < heap_blocks);
       ++bin_blocks;

       /* Check membership before dereferencing the bin node. */
       int found = 0;
       for (Block* h = head; h != NULL; h = h->next)
       {
           if (h == b)
           {
               found = 1;
               break;
           }
       }
       assert(found);

       assert(b->is_free == 1);
       assert(b->is_mapped == 0);
       assert(bin_index(b->size) == i);
       assert(b->free_prev == previous);

       previous = b;
       }
    }

    assert(bin_blocks == free_blocks);
}

#else

#define check_heap() ((void)0)

#endif

/* Caller must hold heap_mutex; aligned has passed align_size(). */
static void* malloc_locked(size_t size, size_t aligned)
{
    check_heap();

    Block* block = find_free_block(aligned);
    if (block != NULL)
    {
        bin_remove(block);

        split_block(block, aligned);
        block->is_free = 0;
        return block_to_ptr(block);
    }

    /* Let the caller perform mmap after releasing heap_mtx. */
    if (size >= MMAP_THRESHOLD) return NULL; 
    
    block = request_heap(aligned);
    if (block == NULL)  return NULL;

    return block_to_ptr(block);
}

static int adjacent(Block* l, Block* r)
{
    return (unsigned char*)l + HEADER_SIZE + l->size == (unsigned char*)r; // no padding adjacent
}

static void merge_next(Block* block)
{
    Block* nxt = block->next;
    block->size += HEADER_SIZE + nxt->size;
    block->next = nxt->next;

    if (block->next != NULL) block->next->prev = block;
    else tail = block;
}

/* Caller must hold heap_mutex; ptr refers to a live SBRK block */
static void free_locked(void* ptr)
{
    Block* block = ptr_to_block(ptr);

    block->is_free = 1;
    if (block->prev != NULL && block->prev->is_free && adjacent(block->prev, block))
    {
        Block* prevb = block->prev;
        
        bin_remove(prevb);
        merge_next(prevb);

        block = prevb;
    }

    while (block->next != NULL && block->next->is_free && adjacent(block, block->next))
    {
        bin_remove(block->next);
        merge_next(block);
    }

    bin_insert(block);

    check_heap();
}

void* Malloc(size_t size)
{
    /* check size -> calculate align -> lock -> operate heap -> unlock */
    size_t aligned;
    if (!align_size(size, &aligned)) return NULL;

    int err = pthread_mutex_lock(&heap_mtx);
    if (err != 0) abort();

    void* ptr = malloc_locked(size, aligned);

    err = pthread_mutex_unlock(&heap_mtx);
    if (err != 0) abort();

    if (ptr != NULL) return ptr;

    /* No reusable heap lock; map large requests without heap_mtx. */
    if (size >= MMAP_THRESHOLD)
    {
        Block* blk = request_mapped(aligned);
        if (!blk) return NULL;
        
        return block_to_ptr(blk);
    }
    
    return NULL;
}

void Free(void* ptr)
{
    if (!ptr) return;

    Block* block = ptr_to_block(ptr);

    /* Mapped blocks do not belong to the shared heap list. */
    if (block->is_mapped)
    {
        munmap(block, HEADER_SIZE + block->size);
        return ;
    }

    // Heap list
    int err = pthread_mutex_lock(&heap_mtx);
    if (err != 0) abort();

    free_locked(ptr);

    err = pthread_mutex_unlock(&heap_mtx);
    if (err != 0) abort();
}

