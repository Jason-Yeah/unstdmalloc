# Malloc

This `malloc` implementation is a simplified demonstration based on `ptmalloc` from `Glibc`, utilizing a `chunk` and `freelist` structure. The `freelist` is searched using a priority-based traversal to locate an available block; if none is found, the allocator uses `sbrk` for requests smaller than 128 KB, and `mmap` for requests exceeding that size.

Memory deallocation is handled by marking a chunk as free and immediately merging it with adjacent free blocks to prevent fragmentation; 16-byte alignment is used.

## API

```c
void* Malloc(size_t size); 
// Returns the address of the payload on success, or NULL on failure.

void Free(void* allocp);
```

Use `unstdlib.h` for API management.

## Test

- Normal and debug builds passed single-thread, concurrent, and all eight bin tests. An additional 20 concurrent runs per build passed. UBSan reported no issues in the checked bin and concurrent tests.
- Small-request throughput improved by 1.38x, 1.59x, 2.50x, and 4.82x at 1, 2, 4, and 8 threads versus linear scanning, with heap checks disabled. Large mmap-request throughput was broadly unchanged.

Conclusion: No correctness failures were detected. Bins improve small-request throughput, but the global mutex still limits multithreaded scaling.

See [test.md](test.md) for detailed results, methodology, and limitations.

