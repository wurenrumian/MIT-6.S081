# Lab 5: Lazy allocation(lazy 分支)——学习报告

> 本 lab 让 `sbrk` 变"懒":申请内存时不真给,等进程第一次访问那块地址、触发**缺页异常**时才真正分配。这是现代操作系统的常见优化(申请几百 MB 但只用一点点时不浪费物理内存)。
>
> 评分:`python3 ./grade-lab-lazy` → **Score: 119/119**(含完整 usertests,见文末)。

---

## 0. 心智模型:把"分配"推迟到"第一次访问"

原版 `sbrk(n)` 立刻 kalloc + mappages 分配 n 字节。惰性分配把它拆成两步:

```
sbrk(n)  只做:p->sz += n          (登记"我有这么大",但页表里啥也没加)
   │
   ▼ 进程访问新地址
缺页异常(scause 13/15)→ 内核当场 kalloc 一页并 mappages → 返回用户重试该指令
```

**关键**:进程访问一个"已 sbrk 但未分配"的地址时,MMU 找不到映射 → 触发缺页 → 落到 `usertrap`。我们在那里按需分配。对用户程序完全透明。

---

## 1. 建议阅读顺序(★ 重点)

1. **`kernel/sysproc.c` 的 `sys_sbrk`**:看它现在多"懒"——只改 `p->sz`,不分配。
2. **`kernel/trap.c` 的 `usertrap`**:新增的 `scause==13||15` 分支,是缺页的入口。
3. **`kernel/vm.c` 的 `lazy_alloc`**:真正的分配逻辑 + 合法性判断(哪些缺页该分配、哪些该杀进程)。这是全篇核心。
4. **容错三处**:`walkaddr`、`uvmunmap`、`uvmcopy` 为什么要能容忍"没分配的页"。理解了这三处,就懂了惰性分配对内核其它代码的连锁影响。

---

## 2. 逐题讲解

### 2.1 让 sbrk 变懒(`sys_sbrk`)

- **增长**(n>0):只 `p->sz += n`,不 kalloc、不 mappages。
- **缩小**(n<0):要立刻真正释放,调 `uvmdealloc`(它已能容忍从未分配的页)。

### 2.2 缺页处理 `lazy_alloc`(核心)

当进程访问未分配地址时,`usertrap` 里 `scause==13`(读缺页)或 `15`(写缺页),`stval` 寄存器存着出错地址。`lazy_alloc(va)` 判断并处理:

- **该分配**:`va` 落在 `[栈顶, p->sz)` → kalloc 一页、清零、mappages 映射进用户页表。
- **该杀进程**(返回 -1):
  - `va >= p->sz`:超过进程逻辑大小,越界;
  - `va < 栈指针`:落在用户栈下方(含守护页),是栈溢出或野指针。堆是往高地址长的,合法的惰性缺页一定在栈之上;
  - `kalloc` 失败:物理内存耗尽。

### 2.3 容错三处(最容易漏、导致 panic 的地方)

惰性分配打破了一个原有假设:"[0,sz) 里的页一定都已映射"。所以凡是遍历这个区间的代码都要改成"遇到没映射的页就跳过",否则会 panic:

| 函数 | 场景 | 改法 |
|------|------|------|
| `uvmunmap` | 进程退出/缩容释放内存,遇到从未分配的页 | `panic` 改成 `continue` |
| `uvmcopy` | `fork` 复制父进程内存,遇到未分配的页 | `panic` 改成 `continue` |
| `walkaddr` | **内核**要读写用户的惰性内存(如 `read()` 写入刚 sbrk 的缓冲区) | 页缺失时当场 `lazy_alloc` 再重新 walk |

> 第三处最巧妙:系统调用把一个惰性地址传给内核(如 `read(fd, buf, n)` 里 `buf` 是刚 sbrk 的),内核用 `copyout`→`walkaddr` 访问它。此时**不会触发缺页**(是内核在访问),所以必须在 `walkaddr` 里主动补分配。

---

## 3. 留痕索引

`grep -rn "LAB lazy" kernel/` 可看全部改动。

| 文件 | 改了什么 |
|------|----------|
| `kernel/sysproc.c` | `sys_sbrk` 改为惰性(只改 sz,负数才 dealloc) |
| `kernel/trap.c` | `usertrap` 加 `scause 13/15` 缺页分支 |
| `kernel/vm.c` | 新增 `lazy_alloc`;`walkaddr` 缺页时补分配;`uvmunmap`/`uvmcopy` 容忍未分配页 |
| `kernel/defs.h` | 声明 `lazy_alloc` |
| `Makefile` | 兼容:新增 `-Wno-error=incompatible-pointer-types`(GCC16 对 usertests.c 的严格检查) |
| `time.txt` | 耗时 |

---

## 4. 验证

```sh
make qemu
$ lazytests     # test lazy alloc / test lazy unmap 应 OK
$ echo hi       # sbrk 惰性后基本命令仍正常
$ usertests     # 应 ALL TESTS PASSED
# 退出:Ctrl-A X

python3 ./grade-lab-lazy
```

**本次实测:**

```
== Test lazytests: lazy: map == OK
== Test lazytests: lazy: unmap == OK
== Test usertests: (全部子项) == OK
== Test time == OK
Score: 119/119
```

---

## 附:学习增强

### 前置知识(动手前先弄懂)
- 缺页异常:scause 13(读缺页)/15(写缺页),`r_stval()` 是出错地址。
- pgtbl 的 `walk`/`mappages`/`walkaddr`,以及用户地址布局(堆在栈之上)。
- (通用材料见 master 分支 `reports/术语与概念速查表.md` 第 1、2 节。)

### 常见报错与排查
| 现象 | 原因 | 排查 |
|------|------|------|
| `panic: uvmunmap: not mapped` | 释放/退出时遇到从未缺页分配的惰性页 | `uvmunmap` 把 panic 改成 `continue`(跳过未映射) |
| `usertests` 里读/写崩(sbrkarg 等) | 内核访问惰性地址,walkaddr 返回 0 未补分配 | 在 `walkaddr` 缺页时调用 `lazy_alloc` 再重新 walk |
| 访问栈下方/守护页没被杀 | `lazy_alloc` 合法性判断漏了 | 加 `va < PGROUNDDOWN(p->trapframe->sp)` → 非法 |
| fork 子进程崩 | uvmcopy 遇到未分配页 panic | uvmcopy 把 panic 改成 `continue` |

### 易错点自查清单
- [ ] `sys_sbrk` 增长时**只改 `p->sz`**,不分配;负数才 `uvmdealloc`。
- [ ] `lazy_alloc` 合法性:`va >= p->sz` 或 `va < 栈指针` → 返回 -1 杀进程。
- [ ] 三处**容错**:`uvmunmap`、`uvmcopy` 跳过未映射页;`walkaddr` 缺页补分配。
- [ ] 缺页分支要处理 scause **13 和 15**。
