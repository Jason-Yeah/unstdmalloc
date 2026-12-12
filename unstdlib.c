/* glibc: sbrk */
#define _DEFAULT_SOURCE

#include "unstdlib.h"

/* SIZE_MAX */
#include <stdint.h>
#include <unistd.h>
#include <sys/mman.h>
#include <assert.h>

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

    if (rest->next != NULL) rest->next->prev = rest;
    else tail = rest;

    block->next = rest;
    block->size = size;
}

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
}

void* Malloc(size_t size)
{
    check_heap();

    size_t aligned;
    if (!align_size(size, &aligned))  return NULL;

    Block* block = find_free_block(aligned);
    if (block != NULL)
    {
        split_block(block, aligned);
        block->is_free = 0;
        return block_to_ptr(block);
    }

    if (size >= MMAP_THRESHOLD) block = request_mapped(aligned);
    else block = request_heap(aligned);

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

void Free(void* ptr)
{
    if (ptr == NULL) return;
    Block* block = ptr_to_block(ptr);

    if (block->is_mapped)
    {
        munmap(block, HEADER_SIZE + block->size);
        return ;
    }
    block->is_free = 1;
    if (block->prev != NULL && block->prev->is_free && adjacent(block->prev, block))
    {
        block = block->prev;
        merge_next(block);
    }

    while (block->next != NULL && block->next->is_free && adjacent(block, block->next))
        merge_next(block);

    check_heap();
}
