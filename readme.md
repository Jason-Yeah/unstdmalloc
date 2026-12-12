# Malloc

Malloc 是对 `Glibc` 中 `ptmalloc` 简易实现的 demo，采用 `chunk` + `freelist` 实现。`freelist` 采用优先遍历方式寻找可用快，如果没有，少于 128KB 采用 `sbrk`，大于 采用 `mmap`。

内存释放采用把 chunk 标记空闲，并直接合并相邻空闲块，防止碎片，采用 16B 字节对齐

api:

```c
void* Malloc(size_t size); 
// 成功返回有效载荷地址，失败返回 NULL

void Free(void* allocp);
```

采用 `unstdlib.h` 管理 api。

