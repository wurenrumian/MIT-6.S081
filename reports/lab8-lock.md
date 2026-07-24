# Lab 8: Locks(lock 分支)——学习报告

> 主题是**降低锁争用**:一把大锁在多核下会成为瓶颈,把它拆成多把细粒度锁,让并发操作互不阻塞。两个任务:①内存分配器改成**每 CPU 一条空闲链**;②磁盘缓冲池改成**哈希分桶、每桶一锁**。
>
> 评分:`python3 ./grade-lab-lock` → **Score: 70/70**(含完整 usertests,见文末)。

---

## 0. 心智模型:一把大锁 → 多把小锁

原来 `kalloc` 全局一条空闲链一把锁、`bcache` 全局一个 LRU 链一把锁。多核同时申请内存 / 读盘时,大家都卡在这一把锁上排队(锁争用)。

优化思路:**把被保护的数据结构拆开,每一份配一把自己的锁**。只要不同 CPU / 不同磁盘块落到不同的分片,就能真正并行,锁争用几乎消失。评分脚本靠 `stats` 机制统计每把锁"acquire 时自旋等待的次数"来判定争用是否降下来了。

---

## 1. 建议阅读顺序(★ 重点)

1. **`kernel/kalloc.c`**:先看这个,套路简单——`kmem[NCPU]`,每 CPU 一条链;`kfree` 放本地,`kalloc` 本地空了去别人那"偷"。
2. **`kernel/bio.c` 的 `bget`**:这是本 lab 的难点。理解三步:本桶快查 → 拿淘汰锁再查一遍 → 全局找最久未用的牺牲品并搬桶。
3. 重点体会 `bget` 里**加锁顺序 + 淘汰锁**是怎么一起保证"不死锁、不给同一个块分配两个缓冲区"的。

---

## 2. 逐题讲解

### 2.1 kalloc:每 CPU 空闲链(kalloctest 20 + sbrkmuch 10)

- **数据结构**:`struct { spinlock lock; run *freelist; } kmem[NCPU];`——每个 CPU 一条链一把锁。
- **`kfree`**:释放到**当前 CPU** 的链。用 `push_off/pop_off` 关中断包住 `cpuid()`——因为读 cpuid 必须在关中断下进行(否则可能读完就被迁移到别的核)。
- **`kalloc`**:先拿本 CPU 的;若本 CPU 链空了,**遍历其它 CPU 的链去"偷"一页**(steal)。
- **锁命名**:所有锁都叫 `"kmem"`,评分脚本按名字归组统计争用。因为绝大多数分配/释放只碰本 CPU 的锁,争用几乎为 0 → test1/test2 通过。

### 2.2 bcache:哈希分桶(bcachetest 20)

把缓冲池按 `blockno % NBUCKET`(取 13)分成 13 个桶,每桶一条哈希链一把锁,并**丢弃全局 LRU 链表**,改用每个缓冲区的 `lastuse` 时间戳来近似 LRU。

`bget(dev, blockno)` 三步:
1. **本桶快查**:只拿本桶锁,命中直接 `refcnt++` 返回。这是最常见的快路径,不同桶互不干扰。
2. **拿淘汰锁再查一遍本桶**:未命中时先拿 `evict_lock`(把整个淘汰过程串行化),再查一遍本桶——防止我们放锁的空档里别的 CPU 已经把这个块装进来了(避免同一块被分配两个缓冲区)。
3. **全局找牺牲品**:遍历所有桶,挑一个 `refcnt==0` 且 `lastuse` 最小(最久未用)的缓冲区;若它不在目标桶,就从原桶摘下、挂到目标桶。

- **`brelse`**:不再挪 LRU 链,只在 `refcnt` 归零时记录 `lastuse = ticks`。只用本桶锁。
- **`bpin`/`bunpin`**:改用本桶锁。

**两个最烧脑的正确性点**:
- **不死锁**:第三步会同时持有多把桶锁,加锁顺序看似乱,但有 `evict_lock` 把整个淘汰路径**串行化**——任意时刻只有一个 CPU 在持有多把桶锁,而快路径/brelse 都只持一把锁且不等待,不构成循环等待。
- **不重复分配**:第二步"拿淘汰锁后重查本桶"确保并发的两个 miss 不会给同一个块各建一个缓冲区。

---

## 3. 留痕索引

`grep -rn "LAB lock" kernel/` 可看全部改动。

| 文件 | 改了什么 |
|------|----------|
| `kernel/kalloc.c` | `kmem[NCPU]` 每 CPU 空闲链;kfree 放本地、kalloc 偷别家 |
| `kernel/buf.h` | `struct buf` 加 `lastuse` 时间戳 |
| `kernel/bio.c` | 哈希分 13 桶、每桶一锁 + 淘汰锁;bget 三步;brelse/bpin/bunpin 用桶锁 |
| `Makefile` / `time.txt` | 工具链兼容 / 耗时 |

> `kernel/stats.c`、`kernel/sprintf.c` 是评分统计脚手架(统计锁争用),未改。

---

## 4. 验证

```sh
make qemu
$ kalloctest    # test1/test2 应 OK(kmem 锁争用降为 0)
$ bcachetest    # test0/test1 应 OK
$ usertests     # 应 ALL TESTS PASSED
# 退出:Ctrl-A X

python3 ./grade-lab-lock
```

**本次实测:**

```
== Test kalloctest: test1 == OK
== Test kalloctest: test2 == OK
== Test kalloctest: sbrkmuch == OK
== Test bcachetest: test0 == OK
== Test bcachetest: test1 == OK
== Test usertests == OK
Score: 70/70
```

---

## 附:学习增强

### 前置知识(动手前先弄懂)
- 自旋锁 acquire/release;`push_off/pop_off`(读 `cpuid()` 要关中断)。
- 锁争用为何拖慢多核;拆锁的两种手法:每 CPU 数据、哈希分桶。
- 死锁与加锁顺序。
- (通用材料见 master 分支 `reports/术语与概念速查表.md` 第 4 节。)

### 常见报错与排查
| 现象 | 原因 | 排查 |
|------|------|------|
| kalloctest test1/test2 未过 | kmem 锁仍争用高,或没按 CPU 拆 | 每 CPU 一条链一把锁;本地空才去偷 |
| `panic: acquire`(已持有) | 同一 CPU 重复 acquire 同一把锁 | 检查 kfree/kalloc 里 push_off 配对 pop_off |
| bcache 死锁/卡死 | bget 里多把桶锁加锁顺序不一致 | 用 `evict_lock` 串行化淘汰路径 |
| bcachetest test0 争用高 | 分桶没生效或桶锁名不对 | 桶锁命名 "bcache",按 blockno 哈希分桶 |
| 同一块被装进两个缓冲区 | miss 后没重查本桶 | 拿到 evict_lock 后**再查一遍本桶** |

### 易错点自查清单
- [ ] `cpuid()` 读取必须包在 `push_off()/pop_off()` 里。
- [ ] kalloc 本 CPU 链空了要去**别的 CPU 偷**。
- [ ] bcache:`evict_lock` 串行化淘汰,避免死锁 + 重复分配。
- [ ] 淘汰用 `lastuse` 时间戳近似 LRU;`brelse` 只在归零时记时间戳。
- [ ] `proc_freekernelpt`/释放路径不要 double-free。
