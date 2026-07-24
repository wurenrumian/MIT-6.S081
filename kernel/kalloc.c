// Physical memory allocator, for user processes,
// kernel stacks, page-table pages,
// and pipe buffers. Allocates whole 4096-byte pages.

#include "types.h"
#include "param.h"
#include "memlayout.h"
#include "spinlock.h"
#include "riscv.h"
#include "defs.h"

void freerange(void *pa_start, void *pa_end);

extern char end[]; // first address after kernel.
                   // defined by kernel.ld.

struct run {
  struct run *next;
};

struct {
  struct spinlock lock;
  struct run *freelist;
} kmem;

// [6.S081 LAB cow] 每个物理页的"引用计数":有多少个进程/映射正在共享它。
// COW fork 让父子共享物理页时 +1;kfree 时 -1,只有减到 0 才真正回收。
// 用物理地址除以页大小作下标。
struct {
  struct spinlock lock;
  int count[PHYSTOP / PGSIZE];
} kref;

#define PA2IDX(pa) (((uint64)(pa)) / PGSIZE)

void
kinit()
{
  initlock(&kmem.lock, "kmem");
  initlock(&kref.lock, "kref");
  freerange(end, (void*)PHYSTOP);
}

void
freerange(void *pa_start, void *pa_end)
{
  char *p;
  p = (char*)PGROUNDUP((uint64)pa_start);
  for(; p + PGSIZE <= (char*)pa_end; p += PGSIZE){
    // 先把计数置 1,这样下面 kfree 把它减到 0 → 正常进入空闲链表。
    kref.count[PA2IDX(p)] = 1;
    kfree(p);
  }
}

// [6.S081 LAB cow] 物理页引用计数 +1。COW 共享一页时调用。
void
kincref(uint64 pa)
{
  acquire(&kref.lock);
  kref.count[PA2IDX(pa)]++;
  release(&kref.lock);
}

// Free the page of physical memory pointed at by v,
// which normally should have been returned by a
// call to kalloc().  (The exception is when
// initializing the allocator; see kinit above.)
void
kfree(void *pa)
{
  struct run *r;

  if(((uint64)pa % PGSIZE) != 0 || (char*)pa < end || (uint64)pa >= PHYSTOP)
    panic("kfree");

  // [6.S081 LAB cow] 先减引用计数;若还有别的映射在用这页,就此打住,不真正回收。
  acquire(&kref.lock);
  if(--kref.count[PA2IDX(pa)] > 0){
    release(&kref.lock);
    return;
  }
  release(&kref.lock);

  // Fill with junk to catch dangling refs.
  memset(pa, 1, PGSIZE);

  r = (struct run*)pa;

  acquire(&kmem.lock);
  r->next = kmem.freelist;
  kmem.freelist = r;
  release(&kmem.lock);
}

// Allocate one 4096-byte page of physical memory.
// Returns a pointer that the kernel can use.
// Returns 0 if the memory cannot be allocated.
void *
kalloc(void)
{
  struct run *r;

  acquire(&kmem.lock);
  r = kmem.freelist;
  if(r)
    kmem.freelist = r->next;
  release(&kmem.lock);

  if(r){
    memset((char*)r, 5, PGSIZE); // fill with junk
    // [6.S081 LAB cow] 新分配的页,引用计数从 1 开始。
    acquire(&kref.lock);
    kref.count[PA2IDX(r)] = 1;
    release(&kref.lock);
  }
  return (void*)r;
}
