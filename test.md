# Allocator Test Report

## Scope and Environment

This report covers the `DEBUG_CHECK` switch and the eight-class segregated free lists. The allocator still uses one global heap mutex; independent mmap/munmap operations run outside that mutex.

- CPU: Intel Core Ultra 5 225H; 14 logical CPUs exposed.
- OS: Linux 6.6.87.2-microsoft-standard-WSL2, x86-64.
- Compiler: GCC 13.3.0.
- Normal build: `-std=c11 -O2 -g -Wall -Wextra -Wpedantic -pthread`.
- Checked build: normal flags plus `-DDEBUG_CHECK -UNDEBUG`.

## Correctness Results

| Test | Result |
|---|---|
| Full build | Passed; no compiler warnings |
| Existing single-thread tests, normal and checked builds | Passed |
| Six-thread tests, normal and checked builds | Passed |
| Eight targeted bin scenarios, normal and checked builds | All passed |
| 20 additional normal concurrent runs | Passed |
| 20 additional checked concurrent runs | Passed |
| Checked bin scenarios under UBSan | Passed; no diagnostics |
| Checked concurrent test under UBSan | Passed; no diagnostics |
| Demo | Passed |

Each concurrent run uses six threads and 18,000 random allocation/free operations, plus setup and cleanup. It checks payload integrity, alignment, invalid-size handling, and synchronized cross-thread ownership transfer. The 40 additional runs execute 720,000 random operations in total.

### Targeted Bin Tests

`test_bins.c` includes the allocator implementation for white-box access to private metadata. It is not linked with another allocator object. Each scenario runs in a separate child process, forked before any threads are created, so allocator state cannot leak between scenarios. Checks remain active with `NDEBUG` defined.

| Scenario | What is checked |
|---|---|
| Classification and insert/remove | Every class boundary, `SIZE_MAX` classification, insertion, and removal of middle, tail, head, and sole nodes |
| Search | Skipping an undersized head in the same bin and searching a larger class when necessary |
| Split | Reusing the original block, removing the allocated portion from bins, and registering the remainder exactly once |
| No split | Retaining the original block size when the remainder cannot hold a header and minimum payload |
| Left coalescing | Removing the left neighbor before merging and registering the final block |
| Right coalescing | Removing the right neighbor before merging and registering the final block |
| Two-sided coalescing | Combining both neighbors, migrating to the correct class, and reusing the combined block |
| mmap isolation | Keeping an independent mapped block out of the heap list and bins, then releasing it without changing heap structure |

The checked build additionally verifies physical-list links, alignment, coalescing invariants, bin membership, size classes, free-list back-links, and equality of physical free-block and bin-node counts. Bin traversal is bounded by the physical block count to detect cycles.

## Performance Results

### Method

- Compare the retained pre-bin linear-scan executable with the current bin implementation.
- Disable heap checking in both versions. The retained baseline used `-DNDEBUG`; the current default build omits `DEBUG_CHECK`.
- Both versions already move independent mmap/munmap operations outside the heap mutex.
- Run each configuration five times in fresh processes; alternate version order and report median throughput.
- Use 1, 2, 4, or 8 workers with a start barrier and 32 private slots per worker.
- Small requests: 16–1039 bytes; 400,000 allocation/free operations total across workers.
- Large requests: 128 KiB through 128 KiB + 4095 bytes; 40,000 operations total.
- Touch and verify payload endpoints, not the entire payload.
- Time from barrier release through worker joins. Final cleanup frees are timed but excluded from the operation numerator.

Throughput is aggregated across all workers, in millions of individual `Malloc` or `Free` calls per second. One operation is not an allocation/free pair.

### Small Requests

| Threads | Linear scan, Mops/s | Bins, Mops/s | Bins / linear |
|---|---:|---:|---:|
| 1 | 18.606 | 25.696 | 1.38x |
| 2 | 7.918 | 12.574 | 1.59x |
| 4 | 3.255 | 8.137 | 2.50x |
| 8 | 1.211 | 5.832 | 4.82x |

### Large mmap Requests

| Threads | Linear scan, Mops/s | Bins, Mops/s | Bins / linear |
|---|---:|---:|---:|
| 1 | 0.315 | 0.332 | 1.05x |
| 2 | 0.213 | 0.220 | 1.03x |
| 4 | 0.215 | 0.211 | 0.98x |
| 8 | 0.194 | 0.194 | 1.00x |

### Conclusions and Limits

- No correctness failures were detected in these tests. UBSan is not a data-race detector, and passing tests does not prove thread safety for every execution.
- Bins improve small-request throughput in this workload, consistent with less list-search work while holding the heap mutex. Lock hold time was not measured directly.
- Bins do not remove serialization: eight-thread small-request throughput remains below single-thread throughput.
- Large mmap-request throughput is broadly unchanged; the test does not establish a meaningful improvement for that path.
- The new free-list pointers increase the x86-64 block header from 32 to 48 bytes. Results measure the combined implementation change, not an isolated lookup algorithm.
- Worker count also changes the number of live blocks and heap layout. These are local, short-running microbenchmarks without CPU pinning or confidence intervals, not general scalability guarantees.
- The retained linear baseline is a temporary executable from the earlier session, not a versioned source snapshot. The current benchmark is reproducible from this repository; reproducing the exact baseline comparison requires preserving that earlier implementation.

## Reproduction

```sh
make clean
make all test test-debug

# Repeated concurrent validation
for i in $(seq 1 20); do
    ./test_threads && ./test_threads_debug || exit 1
done

# Current-version throughput; output: workload,threads,seconds,operations_per_second
make bench_malloc
for mode in 0 1; do
    for threads in 1 2 4 8; do
        for repeat in 1 2 3 4 5; do
            ./bench_malloc "$threads" "$mode"
        done
    done
done

# Undefined-behavior checks; no second allocator object for test_bins.c
out=$(mktemp -d)
cc -std=c11 -O1 -g -pthread -DDEBUG_CHECK \
    -fsanitize=undefined -fno-sanitize-recover=all -I. \
    test_bins.c -o "$out/bins-ubsan"
"$out/bins-ubsan"
cc -std=c11 -O1 -g -pthread -DDEBUG_CHECK \
    -fsanitize=undefined -fno-sanitize-recover=all -I. \
    unstdlib.c test_threads.c -o "$out/threads-ubsan"
"$out/threads-ubsan"
```
