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

// [6.S081 LAB lock · 任务1] 把"一条全局空闲链 + 一把大锁"拆成"每个 CPU 一条链一把锁"。
// 绝大多数 kalloc/kfree 只碰本 CPU 的链,几乎不争锁;只有本 CPU 链空了,才去别的 CPU 那"偷"。
struct {
  struct spinlock lock;
  struct run *freelist;
} kmem[NCPU];

void
kinit()
{
  // 所有锁都叫 "kmem",这样评分脚本的统计会把它们归为一组一起看争用情况。
  for(int i = 0; i < NCPU; i++)
    initlock(&kmem[i].lock, "kmem");
  freerange(end, (void*)PHYSTOP);
}

void
freerange(void *pa_start, void *pa_end)
{
  char *p;
  p = (char*)PGROUNDUP((uint64)pa_start);
  for(; p + PGSIZE <= (char*)pa_end; p += PGSIZE)
    kfree(p);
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

  // Fill with junk to catch dangling refs.
  memset(pa, 1, PGSIZE);

  r = (struct run*)pa;

  // [6.S081 LAB lock] 释放到"当前 CPU"的空闲链。
  // push_off 关中断,防止读到 cpuid() 后被调度到别的核上(cpuid 必须在关中断时读)。
  push_off();
  int c = cpuid();
  acquire(&kmem[c].lock);
  r->next = kmem[c].freelist;
  kmem[c].freelist = r;
  release(&kmem[c].lock);
  pop_off();
}

// Allocate one 4096-byte page of physical memory.
// Returns a pointer that the kernel can use.
// Returns 0 if the memory cannot be allocated.
void *
kalloc(void)
{
  struct run *r;

  push_off();
  int c = cpuid();

  // 先从本 CPU 的空闲链拿。
  acquire(&kmem[c].lock);
  r = kmem[c].freelist;
  if(r)
    kmem[c].freelist = r->next;
  release(&kmem[c].lock);

  // [6.S081 LAB lock] 本 CPU 没货了,就去别的 CPU 的空闲链"偷"一页。
  if(r == 0){
    for(int i = 0; i < NCPU; i++){
      if(i == c)
        continue;
      acquire(&kmem[i].lock);
      if(kmem[i].freelist){
        r = kmem[i].freelist;
        kmem[i].freelist = r->next;
        release(&kmem[i].lock);
        break;
      }
      release(&kmem[i].lock);
    }
  }
  pop_off();

  if(r)
    memset((char*)r, 5, PGSIZE); // fill with junk
  return (void*)r;
}
