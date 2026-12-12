/* glibc: sbrk */
#define _DEFAULT_SOURCE

#include "unstdlib.h"

/* SIZE_MAX */
#include <stdint.h>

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
};

/* Round the block size up to the nearest multiple of 16. */
#define HEADER_SIZE ALIGN_UP16(sizeof(Block))

static Block *head = NULL;
static Block *tail = NULL;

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

/**
 * First Fit: Returns the first free block with sufficient capacity.
 * `size` must be aligned; returns NULL if not found.
 */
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

