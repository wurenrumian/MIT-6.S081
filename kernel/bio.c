// Buffer cache.
//
// The buffer cache is a linked list of buf structures holding
// cached copies of disk block contents.  Caching disk blocks
// in memory reduces the number of disk reads and also provides
// a synchronization point for disk blocks used by multiple processes.
//
// Interface:
// * To get a buffer for a particular disk block, call bread.
// * After changing buffer data, call bwrite to write it to disk.
// * When done with the buffer, call brelse.
// * Do not use the buffer after calling brelse.
// * Only one process at a time can use a buffer,
//     so do not keep them longer than necessary.


#include "types.h"
#include "param.h"
#include "spinlock.h"
#include "sleeplock.h"
#include "riscv.h"
#include "defs.h"
#include "fs.h"
#include "buf.h"

// [6.S081 LAB lock · 任务2] 原来整个缓冲池只有一把大锁 bcache.lock,
// 多核并发读写不同磁盘块时全卡在这把锁上。现在按 blockno 哈希分成 NBUCKET 个桶,
// 每桶一把锁,一条哈希链。操作不同桶的 CPU 互不干扰,锁争用大幅下降。
#define NBUCKET 13
#define HASH(blockno) ((blockno) % NBUCKET)

struct {
  struct buf buf[NBUF];

  struct spinlock lock[NBUCKET];   // 每个桶一把锁
  struct buf head[NBUCKET];        // 每个桶一条哈希链(带哨兵头节点)

  // 淘汰锁:当某个桶未命中、需要从"全体缓冲区"里找一个空闲块回收时,用它把整个
  // 淘汰过程串行化,避免两个 CPU 同时为同一个块分配出两个缓冲区。
  struct spinlock evict_lock;
} bcache;

void
binit(void)
{
  struct buf *b;

  for(int i = 0; i < NBUCKET; i++){
    initlock(&bcache.lock[i], "bcache");
    bcache.head[i].prev = &bcache.head[i];
    bcache.head[i].next = &bcache.head[i];
  }
  initlock(&bcache.evict_lock, "bcache_evict");

  // 初始时把所有缓冲区都挂到 0 号桶,后续按需被"偷"到别的桶。
  for(b = bcache.buf; b < bcache.buf+NBUF; b++){
    initsleeplock(&b->lock, "buffer");
    b->refcnt = 0;
    b->lastuse = 0;
    b->next = bcache.head[0].next;
    b->prev = &bcache.head[0];
    bcache.head[0].next->prev = b;
    bcache.head[0].next = b;
  }
}

// Look through buffer cache for block on device dev.
// If not found, allocate a buffer.
// In either case, return locked buffer.
static struct buf*
bget(uint dev, uint blockno)
{
  struct buf *b;
  int h = HASH(blockno);

  // ---- 第一步:先在本桶里找,命中直接返回(快路径,只用本桶锁)----
  acquire(&bcache.lock[h]);
  for(b = bcache.head[h].next; b != &bcache.head[h]; b = b->next){
    if(b->dev == dev && b->blockno == blockno){
      b->refcnt++;
      release(&bcache.lock[h]);
      acquiresleep(&b->lock);
      return b;
    }
  }
  release(&bcache.lock[h]);

  // ---- 第二步:未命中,进入淘汰路径。先拿淘汰锁把这一路串行化 ----
  acquire(&bcache.evict_lock);

  // 拿到淘汰锁后再查一遍本桶:可能在我们放锁的空档,别的 CPU 已经把这个块装进来了。
  acquire(&bcache.lock[h]);
  for(b = bcache.head[h].next; b != &bcache.head[h]; b = b->next){
    if(b->dev == dev && b->blockno == blockno){
      b->refcnt++;
      release(&bcache.lock[h]);
      release(&bcache.evict_lock);
      acquiresleep(&b->lock);
      return b;
    }
  }

  // ---- 第三步:遍历所有桶,挑一个 refcnt==0、lastuse 最小(最久未用)的缓冲区做牺牲品 ----
  // 始终持有本桶锁 h;另外最多再持有"当前最佳牺牲品所在桶"的锁。按桶号递增顺序加锁,不会死锁。
  struct buf *victim = 0;
  int vb = -1;   // 当前最佳牺牲品所在的桶
  for(int i = 0; i < NBUCKET; i++){
    if(i != h)
      acquire(&bcache.lock[i]);
    struct buf *best = 0;
    for(b = bcache.head[i].next; b != &bcache.head[i]; b = b->next){
      if(b->refcnt == 0 && (best == 0 || b->lastuse < best->lastuse))
        best = b;
    }
    if(best && (victim == 0 || best->lastuse < victim->lastuse)){
      // 本桶出现了更优的牺牲品:放掉上一个牺牲品所在桶的锁,保留本桶锁。
      if(vb != -1 && vb != h)
        release(&bcache.lock[vb]);
      victim = best;
      vb = i;
    } else if(i != h){
      release(&bcache.lock[i]);   // 本桶没有更优的,放掉
    }
  }

  if(victim == 0)
    panic("bget: no buffers");

  // 复用牺牲品:改成新的 dev/blockno。
  victim->dev = dev;
  victim->blockno = blockno;
  victim->valid = 0;
  victim->refcnt = 1;

  // 若牺牲品不在目标桶,则从原桶摘下、挂到目标桶 h。
  if(vb != h){
    victim->next->prev = victim->prev;
    victim->prev->next = victim->next;
    release(&bcache.lock[vb]);

    victim->next = bcache.head[h].next;
    victim->prev = &bcache.head[h];
    bcache.head[h].next->prev = victim;
    bcache.head[h].next = victim;
  }

  release(&bcache.lock[h]);
  release(&bcache.evict_lock);
  acquiresleep(&victim->lock);
  return victim;
}

// Return a locked buf with the contents of the indicated block.
struct buf*
bread(uint dev, uint blockno)
{
  struct buf *b;

  b = bget(dev, blockno);
  if(!b->valid) {
    virtio_disk_rw(b, 0);
    b->valid = 1;
  }
  return b;
}

// Write b's contents to disk.  Must be locked.
void
bwrite(struct buf *b)
{
  if(!holdingsleep(&b->lock))
    panic("bwrite");
  virtio_disk_rw(b, 1);
}

// Release a locked buffer.
// [6.S081 LAB lock] 不再维护全局 LRU 链表,只在引用归零时记录"释放时刻"lastuse,
// 供 bget 淘汰时挑最久未用的块。只需本桶锁。
void
brelse(struct buf *b)
{
  if(!holdingsleep(&b->lock))
    panic("brelse");

  releasesleep(&b->lock);

  int h = HASH(b->blockno);
  acquire(&bcache.lock[h]);
  b->refcnt--;
  if(b->refcnt == 0){
    b->lastuse = ticks;   // 记录最后使用时间(racy 读 ticks 无所谓,只用于近似 LRU)
  }
  release(&bcache.lock[h]);
}

void
bpin(struct buf *b) {
  int h = HASH(b->blockno);
  acquire(&bcache.lock[h]);
  b->refcnt++;
  release(&bcache.lock[h]);
}

void
bunpin(struct buf *b) {
  int h = HASH(b->blockno);
  acquire(&bcache.lock[h]);
  b->refcnt--;
  release(&bcache.lock[h]);
}
