# Lab 4: Page tables(pgtbl 分支)——学习报告

> 这是目前**最难**的一个 lab,三个任务层层递进,核心是彻底搞懂 RISC-V 的 **Sv39 三级页表**,以及"每个进程可以有自己的内核页表"这个大胆的设计。
>
> 评分:`python3 ./grade-lab-pgtbl` → **Score: 66/66**(含完整 usertests,见文末)。

---

## 0. 心智模型:Sv39 三级页表

一个 39 位虚拟地址被拆成 3 段 9 位索引 + 12 位页内偏移:

```
 [L2 索引 9位][L1 索引 9位][L0 索引 9位][页内偏移 12位]
      │            │            │
      ▼            ▼            ▼
   顶层页表 ──▶ 中层页表 ──▶ 叶子页表 ──▶ 物理页
```

- 每张页表页含 512 个 PTE(页表项),正好占一页 4KB。
- PTE 里存着"下一级页表 / 物理页"的地址 + 权限位(V 有效、R 读、W 写、X 执行、U 用户可访问)。
- `walk(pagetable, va, alloc)`(vm.c)就是"顺着三级索引往下找 PTE"的核心函数——**先读懂它**。

---

## 1. 建议阅读顺序(★ 重点)

1. **`kernel/vm.c` 的 `walk()`**:三级页表怎么走。这是理解一切的基础。
2. **任务1 vmprint**:`vm.c` 的 `vmprint` / `vmprint_level`。它就是把 walk 的过程"可视化"打印出来,帮你建立页表树的直觉。先看它,收益最大。
3. **`kvminit()`**:全局内核页表是怎么把设备、内核代码直接映射(直映射)的。
4. **任务2 每进程内核页表**:按这个链路读——
   `proc_kpagetable()`(建表)→ `allocproc`(建表+映射内核栈)→ `scheduler`(切换 satp)→ `freeproc`(释放)。
5. **任务3 简化 copyin**:`u2kvmcopy()`(镜像用户映射进内核页表)→ 它在 `userinit/fork/exec/growproc` 里被调用 → `copyin` 转调 `copyin_new`(`vmcopyin.c`)。

---

## 2. 逐题讲解

### 2.1 任务1:打印页表 vmprint(10 分)

- **做什么**:实现 `vmprint(pagetable)`,递归打印整棵页表;在 `exec.c` 里对第一个进程(pid==1)调用一次。
- **要点**:
  - 递归的层级用缩进 `" .."` 的个数表示;
  - 判断"是不是叶子":PTE 没有 R/W/X 位 → 它指向下一级页表,继续递归;有 → 叶子,指向物理页。
- **顺带理解**:输出里下标 0/0/0…是用户低地址(代码/数据/栈),下标 255 那一支是最高地址的 TRAPFRAME / TRAMPOLINE。

### 2.2 任务2:每进程一张内核页表(核心)

原版 xv6 只有一张全局内核页表,所有进程共用。本任务给**每个进程一张私有内核页表**。

- **`proc_kpagetable()`**:新建一张内核页表,映射和全局那张几乎一样(UART/virtio/PLIC/内核代码数据/trampoline)。
  **关键:故意不映射 CLINT**——CLINT 地址 0x2000000 落在用户地址区间,映射了会和用户内存撞车。
- **`allocproc()`**:建私有内核页表 + 分配内核栈并映射进这张表(内核栈从此不在全局表里)。
- **`scheduler()`**:切到某进程前 `w_satp(它的kernelpt)`;它让出 CPU 后切回全局表 `kvminithart()`。
- **`freeproc()`**:先释放内核栈物理页,再用 `proc_freekernelpt()` 只回收页表页(**绝不回收被映射的设备/内核物理页**)。
- **配套改动 `kvmpa()`**:内核栈现在只在进程内核页表里,故 `kvmpa` 要用 `myproc()->kernelpt` 翻译,否则 virtio 磁盘 DMA 会 panic。

### 2.3 任务3:用内核页表简化 copyin(核心)

有了任务2,再往每个进程的内核页表里**镜像一份用户地址映射**,内核就能直接按用户虚拟地址访问用户内存,`copyin` 不必再手动 walk 用户页表。

- **`u2kvmcopy(upt, kpt, start, sz)`**:把用户页表 [start,sz) 的叶子 PTE 复制进内核页表,**并清掉 PTE_U**(S 模式不能访问带 U 的页)。
- **调用点**:任何改变用户地址空间的地方都要同步——`userinit`、`fork`(uvmcopy 后)、`exec`(装载后)、`growproc`(sbrk 增长后)。
- **`copyin`/`copyinstr`** 改为转调 `copyin_new`/`copyinstr_new`(`vmcopyin.c` 提供,内含调用计数供 `stats` 程序读取)。
- **最容易踩的坑**:用户地址不能长到 **PLIC(0x0C000000)之上**,否则镜像会和内核页表里的设备映射冲突。所以 `growproc` 里加了 `if(PGROUNDUP(sz+n) >= PLIC) return -1;`——漏了这条,`usertests` 的 `sbrkmuch` 就会崩。

---

## 3. 留痕索引

`grep -rn "LAB pgtbl" kernel/` 可看全部改动。

| 文件 | 改了什么 |
|------|----------|
| `kernel/vm.c` | vmprint;proc_kpagetable/kvmmap_pgtbl/proc_freekernelpt/u2kvmcopy;kvmpa 改用进程内核页表;copyin/copyinstr 转调 _new |
| `kernel/proc.h` | `struct proc` 加 `kernelpt` |
| `kernel/proc.c` | procinit 去掉全局内核栈映射;allocproc 建私有内核页表+内核栈;freeproc 释放;scheduler 切换 satp;userinit/fork/growproc 同步映射 + PLIC 越界检查 |
| `kernel/exec.c` | 装载后同步用户映射进内核页表;pid==1 时 vmprint |
| `kernel/defs.h` | 新函数声明 |
| `answers-pgtbl.txt` / `time.txt` | 书面题 / 耗时 |

> `kernel/vmcopyin.c`、`kernel/stats.c` 是课程自带脚手架(copyin_new 与统计设备),未改动。

---

## 4. 验证

```sh
make qemu       # 启动时会看到第一个进程的页表被打印出来(vmprint)
$ stats         # 打印 copyin / copyinstr 调用次数
$ usertests     # 应 ALL TESTS PASSED
# 退出:Ctrl-A X

python3 ./grade-lab-pgtbl   # 约需 1 分多钟(usertests)
```

**本次实测:**

```
== Test pte printout == pte printout: OK (2.8s)
== Test answers-pgtbl.txt == answers-pgtbl.txt: OK
== Test count copyin == count copyin: OK (0.7s)
== Test usertests == (68.6s)
  usertests: copyin: OK
  usertests: copyinstr1/2/3: OK
  usertests: sbrkmuch: OK
  usertests: all tests: OK
== Test time == time: OK
Score: 66/66
```

---

## 附:学习增强

### 前置知识(动手前先弄懂)
- **Sv39 三级页表**与 `walk` 的工作原理(这是全 lab 的地基)。
- PTE 标志位、`PTE2PA`/`PA2PTE` 宏、地址布局(memlayout:PLIC/CLINT/内核在哪)。
- 全局内核页表(kvminit)是怎么"直映射"设备和内核的。
- (通用材料见 master 分支 `reports/术语与概念速查表.md` 第 1 节。)

### 常见报错与排查
| 现象 | 原因 | 排查 |
|------|------|------|
| `panic: remap` | 往已映射的 va 又 mappages | 镜像用户映射时**直接写 PTE**(不用 mappages),或先清后映 |
| `panic: freewalk: leaf` | 释放内核页表时把叶子(共享物理页)当页表页 | `proc_freekernelpt` 只回收页表页,**不 free 叶子物理页** |
| virtio 磁盘 DMA 时 panic | `kvmpa` 还在查全局内核页表,但内核栈只在进程内核页表里 | 把 kvmpa 改成 `walk(myproc()->kernelpt, ...)` |
| `usertests sbrkmuch` 崩 | 用户内存长到 PLIC 之上,和设备映射撞车 | `growproc` 加 `if(PGROUNDUP(sz+n) >= PLIC) return -1;` |
| 启动就 fault | 进程内核页表映射了 CLINT,和用户低地址冲突 | `proc_kpagetable` **不要映射 CLINT** |

### 易错点自查清单
- [ ] 进程内核页表**不映射 CLINT**(它的地址落在用户区)。
- [ ] `scheduler` 切进程前 `w_satp(kernelpt)+sfence`,切回时 `kvminithart()`。
- [ ] 内核栈的分配/映射搬进 `allocproc`(映射进进程内核页表);`procinit` 去掉。
- [ ] 镜像用户映射(u2kvmcopy)要**清 PTE_U**(S 模式才能访问)。
- [ ] `growproc` 增长时限制用户地址 < PLIC。
