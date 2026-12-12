#ifndef UNSTDLIB_H
#define UNSTDLIB_H

#include <stddef.h> // size_t

/**
 * Alloc size bytes, return a 16-byte aligned address.
 * Return NULL when size equals 0 or allocing fail.
 */
void* Malloc(size_t size);

/**
 * Release return address from `Malloc`.
 * No operate when ptr equals NULL.
 */
void Free(void* ptr);

#endif // UNSTDLIB_H

