# Malloc

This `malloc` implementation is a simplified demonstration based on `ptmalloc` from `Glibc`, utilizing a `chunk` and `freelist` structure. The `freelist` is searched using a priority-based traversal to locate an available block; if none is found, the allocator uses `sbrk` for requests smaller than 128 KB, and `mmap` for requests exceeding that size.

Memory deallocation is handled by marking a chunk as free and immediately merging it with adjacent free blocks to prevent fragmentation; 16-byte alignment is used.

api:

```c
void* Malloc(size_t size); 
// Returns the address of the payload on success, or NULL on failure.

void Free(void* allocp);
```

Use `unstdlib.h` for API management.

