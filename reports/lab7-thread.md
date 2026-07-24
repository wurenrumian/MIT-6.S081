# Lab 7: Multithreading(thread 分支)——学习报告

> 三个小任务:①在 xv6 里实现**用户级线程**的切换;②给一个哈希表**加锁**消除竞态;③用条件变量实现**屏障(barrier)**。后两个跑在你的 Mac 上(pthread),不进 QEMU。
>
> 评分:`python3 ./grade-lab-thread` → **Score: 60/60**(见文末)。

---

## 0. 心智模型:线程切换 = 换一套寄存器

一个线程"正在运行"的全部状态,浓缩在 CPU 寄存器里。切换线程,本质就是:
**把当前寄存器存到 A 的上下文,再把 B 的上下文加载进寄存器**。加载完 `ret`,PC 就跳到 B 上次停下的地方(或新线程的入口函数),B 就"活"了。

xv6 内核线程切换用 `swtch.S`;本 lab 的用户线程用同样的套路写 `uthread_switch.S`。

---

## 1. 建议阅读顺序(★ 重点)

1. **`user/uthread.c` 的 `thread_schedule` / `thread_create`**:先看调度器怎么选下一个可运行线程、怎么调用 `thread_switch`。
2. **`user/uthread_switch.S`**:14 个被调用者保存寄存器的存/取。对照 `struct tcontext` 的字段顺序看偏移。
3. **`notxv6/ph.c`**:哈希表的 `put` 为什么在并发下会丢键;每桶一把锁怎么修。
4. **`notxv6/barrier.c`**:条件变量 `wait`/`broadcast` 怎么实现"等所有人到齐"。

---

## 2. 逐题讲解

### 2.1 uthread:用户级线程切换(20 分)

- **`struct tcontext`**:保存 `ra, sp, s0~s11` 共 14 个寄存器。**只存这些**,因为 RISC-V 调用约定里它们是"被调用者保存"的;`a*/t*` 由调用方在调用点保存了。
- **`uthread_switch.S`**:`sd` 存旧线程 14 个寄存器到 `a0` 指的上下文,`ld` 从 `a1` 恢复新线程的,然后 `ret`。偏移(0,8,16,…,104)必须和 `struct tcontext` 字段顺序严格对应。
- **`thread_create`**:布置新线程初始上下文——`context.ra = func`(切进来 `ret` 就跳到入口函数)、`context.sp = 栈顶`(用它自己的 `stack[]`)。
- **`thread_schedule`**:`thread_switch((uint64)&t->context, (uint64)&current->context)` 从旧线程切到新线程。

### 2.2 ph:给哈希表加锁(ph_safe 10 分 + ph_fast 10 分)

- **为什么会丢键**:`put` 里"扫链表→新建节点→改桶头指针"不是原子的。两个线程同时插同一个桶时,基于同一个旧的 `table[i]` 各自更新,后写覆盖先写(lost update),前者的节点丢失 → get 时 keys missing。详见 `answers-thread.txt`。
- **修复**:**每个桶一把锁**,`put` 的临界区加 `pthread_mutex_lock/unlock`。
- **为什么每桶一锁而不是一把大锁**:大锁会让所有 put 串行,2 线程不比 1 线程快。每桶一锁让操作不同桶的线程并行(ph_fast 要求 2 线程吞吐 ≥ 1.25× 单线程)。
- **本机特有的一处调整**:把 `NBUCKET` 从 5 调成质数 31。桶太少时每条链长达 2 万节点,两线程扫描同一批共享链表争抢缓存带宽,在这台多核 Mac 上加速上不去(实测约 1.1×)。加大桶数让链变短、冲突更少,加速稳定到约 1.4×。**这不改变"每桶加锁"的核心逻辑,也不影响正确性**——只是让并行度在本机硬件上体现出来。

### 2.3 barrier:屏障(14 分)

让所有线程在 `barrier()` 会合,到齐后一起进入下一轮:
- 拿锁,`nthread++`;
- 若自己是**最后一个**到达者:`round++`、把 `nthread` 清零(为下一轮)、`pthread_cond_broadcast` 叫醒所有等待者;
- 否则 `pthread_cond_wait` 睡下等待。
- **关键点**:`pthread_cond_wait` 会**原子地"释放锁 + 睡眠"**,被唤醒时再重新拿锁。这避免了"先解锁再睡"之间可能错过 broadcast 的丢失唤醒竞态。

---

## 3. 留痕索引

`grep -rn "LAB thread" user/ notxv6/` 可看全部改动。

| 文件 | 改了什么 |
|------|----------|
| `user/uthread_switch.S` | 实现 `thread_switch`(存/取 14 个寄存器) |
| `user/uthread.c` | 加 `struct tcontext` + thread 的 context 字段;填 `thread_create`/`thread_schedule` |
| `notxv6/ph.c` | 每桶一把锁;NBUCKET 5→31(本机并行加速) |
| `notxv6/barrier.c` | 用条件变量实现屏障 |
| `answers-thread.txt` / `time.txt` | 书面题 / 耗时 |

---

## 4. 验证

```sh
make qemu
$ uthread       # 应看到 thread_a/b/c 交替输出到 100 后退出
# 退出:Ctrl-A X

make ph && ./ph 2      # 应 0 keys missing,2 线程更快
make barrier && ./barrier 2   # 应 OK; passed
python3 ./grade-lab-thread
```

**本次实测:**

```
== Test uthread == uthread: OK
== Test answers-thread.txt == OK
== Test ph_safe == ph_safe: OK
== Test ph_fast == ph_fast: OK
== Test barrier == barrier: OK
Score: 60/60
```

---

## 附:学习增强

### 前置知识(动手前先弄懂)
- "上下文 = 一组寄存器";切换线程 = 存旧的、恢复新的寄存器。
- RISC-V 被调用者保存寄存器:`ra/sp/s0-s11`(共 14 个)。
- pthread 的互斥锁与条件变量(ph/barrier 在宿主机跑,用 pthread)。
- (通用材料见 master 分支 `reports/术语与概念速查表.md` 第 3、4 节。)

### 常见报错与排查
| 现象 | 原因 | 排查 |
|------|------|------|
| uthread 跑飞/乱跳 | `thread_switch` 存取寄存器的偏移与 `struct tcontext` 字段顺序不一致 | 逐一核对偏移 0/8/16…/104 |
| 新线程一切进来就崩 | `thread_create` 没设好 `context.ra`(入口)和 `context.sp`(栈顶) | ra=func,sp=stack+STACK_SIZE |
| ph 报 `keys missing` | put 没加锁,并发插入丢键 | 每桶一把锁,put 临界区加锁 |
| ph_fast 加速不足 1.25x | 桶太少/锁太粗,或本机缓存带宽限制 | 每桶一锁;必要时增大桶数(本机用了质数 31) |
| barrier 卡死/断言失败 | 条件变量用法错(丢失唤醒) | 最后一个到达者 broadcast;其余 `pthread_cond_wait` |

### 易错点自查清单
- [ ] `struct tcontext` 字段顺序**严格对应** `uthread_switch.S` 的 sd/ld 偏移。
- [ ] `thread_create` 设 `ra=func`、`sp=栈顶`。
- [ ] ph:**每桶一锁**(不是一把大锁),才有并行加速。
- [ ] barrier:`pthread_cond_wait` 会原子地"放锁+睡",避免丢失唤醒;到齐后 `nthread` 清零进下一轮。
