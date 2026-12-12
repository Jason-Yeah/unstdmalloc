#include "unstdlib.h"

#include <stdint.h>
#include <assert.h>
#include <stdio.h>
#include <string.h>

static void test_random(void)
{
   enum { SLOTS = 32, STEPS = 5000 };

   unsigned char* ptrs[SLOTS] = {0};
   size_t sizes[SLOTS] = {0};
   uint32_t state = 42;

   for (int step = 0; step < STEPS; ++step)
   {
       /* 操作前检查所有仍在使用的内存。 */
       for (size_t i = 0; i < SLOTS; ++i)
       {
           if (ptrs[i] == NULL) continue;

           for (size_t j = 0; j < sizes[i]; ++j)
               assert(ptrs[i][j] == (unsigned char)(i + 1));
       }

       /* 生成可重复的伪随机序列。 */
       state = state * 1664525u + 1013904223u;
       size_t slot = (state >> 16) % SLOTS;

       if (ptrs[slot] != NULL)
       {
           Free(ptrs[slot]);
           ptrs[slot] = NULL;
           sizes[slot] = 0;
       }
       else
       {
           size_t n = 1 + (state >> 8) % 4096;

           /* 偶尔测试大块 mmap 分支。 */
           if (step % 97 == 0)
               n += 128 * 1024;

           ptrs[slot] = Malloc(n);
           assert(ptrs[slot] != NULL);
           assert((uintptr_t)ptrs[slot] % 16 == 0);

           sizes[slot] = n;
           memset(ptrs[slot], (unsigned char)(slot + 1), n);
       }
   }

   /* 最后再校验一次并释放。 */
   for (size_t i = 0; i < SLOTS; ++i)
   {
       if (ptrs[i] != NULL)
       {
           for (size_t j = 0; j < sizes[i]; ++j)
               assert(ptrs[i][j] == (unsigned char)(i + 1));
       }

       Free(ptrs[i]);
   }
}

int main(void)
{
   /* 1. 边界与基本读写 */
   assert(Malloc(0) == NULL);
   assert(Malloc(SIZE_MAX) == NULL);
   Free(NULL);

   unsigned char* p = Malloc(17);
   assert(p != NULL);
   assert((uintptr_t)p % 16 == 0);

   memset(p, 0x5a, 17);
   for (size_t i = 0; i < 17; ++i)
       assert(p[i] == 0x5a);

   Free(p);

   /* 2. 复用、拆分、双向合并 */
   unsigned char* big = Malloc(1024);
   void* guard = Malloc(16);
   assert(big != NULL && guard != NULL);

   uintptr_t original = (uintptr_t)big;
   Free(big);

   unsigned char* a = Malloc(128);
   unsigned char* b = Malloc(128);
   unsigned char* c = Malloc(128);
   assert(a != NULL && b != NULL && c != NULL);

   assert((uintptr_t)a == original);
   assert((uintptr_t)b > (uintptr_t)a + 128);
   assert((uintptr_t)c > (uintptr_t)b + 128);
   assert((uintptr_t)c + 128 <= original + 1024);

   memset(a, 1, 128);
   memset(b, 2, 128);
   memset(c, 3, 128);

   for (size_t i = 0; i < 128; ++i)
   {
       assert(a[i] == 1);
       assert(b[i] == 2);
       assert(c[i] == 3);
   }

   Free(a);
   Free(c);
   Free(b);

   void* merged = Malloc(1024);
   assert(merged != NULL);
   assert((uintptr_t)merged == original);

   Free(merged);
   Free(guard);

   /* 3. mmap 大块分配与释放 */
   size_t large_size = 128 * 1024;
   unsigned char* large = Malloc(large_size);
   assert(large != NULL);
   assert((uintptr_t)large % 16 == 0);

   memset(large, 0xa5, large_size);
   assert(large[0] == 0xa5);
   assert(large[large_size - 1] == 0xa5);

   Free(large);

    test_random();

   puts("All tests passed.");
   return 0;
}
