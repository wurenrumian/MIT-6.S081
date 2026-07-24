# Lab 10: mmap(mmap 分支)——学习报告

> 实现 `mmap`/`munmap`:把一个文件"映射"进进程地址空间,之后像访问内存一样读写文件。核心手法是**懒加载**——mmap 只登记信息、不立刻搬数据,等真正访问某页时才缺页、从文件读入。这是本套 lab 里综合性最强的一个,把前面的页表、缺页、文件、fork/exit 全串起来了。
>
> 评分:`python3 ./grade-lab-mmap` → **Score: 140/140**(含完整 usertests,见文末)。

---

## 0. 心智模型:mmap = 登记一段"文件到内存"的映射,按需搬运

```
mmap(f):  找一个空闲 VMA,记下 [addr, addr+len)、文件、偏移、权限——就返回 addr
   │        (此时页表里啥都没有,一个物理页都没分配)
   ▼ 进程读/写 addr 附近
缺页(scause 13/15)→ mmap_fault:分配一页 → 从文件读入这一页 → 按权限映射 → 重试
   │
   ▼ munmap / 进程退出
若是 MAP_SHARED,把改动写回文件;解除映射、释放页;放掉文件引用
```

**VMA(virtual memory area)** 是关键数据结构:每个进程一张 VMA 表,每条记录一段 mmap 映射的元信息。真正的物理页永远是"用到才分配"。

---

## 1. 建议阅读顺序(★ 重点)

1. **`kernel/proc.h` 的 `struct vma`**:先看这张"映射登记表"里存了什么(地址/长度/文件/偏移/权限/共享位)。
2. **`kernel/sysfile.c` 的 `sys_mmap`**:怎么挑地址、登记 VMA、`filedup` 持有文件。注意此刻不分配任何物理页。
3. **`mmap_fault`**:缺页时怎么分配页 + `readi` 从文件读入 + 按 prot 设权限映射。这是懒加载的心脏。
4. **`vma_unmap` / `sys_munmap`**:怎么写回 MAP_SHARED 的改动、解除映射、调整 VMA 边界。
5. **`fork`(复制 VMA)与 `exit`(`mmap_clean` 清理)**:映射如何随进程生命周期正确传递与回收。

---

## 2. 逐题讲解

### 2.1 mmap(登记映射)

- 检查权限相容:`MAP_SHARED + PROT_WRITE` 要求文件可写(否则改动无法写回);要读映射要求文件可读。
- 找空闲 VMA 槽;地址从 `TRAPFRAME` 之下**向下生长**(放到现有映射的最低地址下方),避开堆栈。
- 登记 addr/length/prot/flags/offset/file,并 `filedup(f)`——映射自己持有文件一份引用,这样即使用户 `close(fd)`,文件也不会被释放(fork_test 靠它)。
- **不分配物理页**,直接返回 addr。

### 2.2 缺页懒加载(mmap_fault)

被 `trap.c` 在 `scause==13/15` 时调用:
1. 找到 va 属于哪条 VMA;不属于任何映射 → 返回 -1(杀进程)。
2. `kalloc` 一页并清零(文件不足一页的尾部保持 0)。
3. `readi` 从文件的 `offset + (va - vma.addr)` 处读入这一页。
4. 按 VMA 的 prot 组合出 PTE 权限(R/W/X + U),`mappages` 映射进用户页表。

### 2.3 munmap(卸载 + 写回)

- `vma_unmap` 逐页处理 `[addr, addr+len)`:
  - 该页从未访问过(`walkaddr` 返回 0)→ 跳过;
  - `MAP_SHARED` → 把该页写回文件对应偏移(**只写到文件末尾,不越界扩大文件**);
  - `uvmunmap` 解除映射并释放物理页。
- 调整 VMA 边界:测试只从**头部或尾部**卸载,不在中间挖洞。头部卸载则 `addr/offset` 前移、`length` 减小;尾部卸载则只减 `length`。整段卸载完 → `fileclose` 放掉文件引用、槽位置空。

### 2.4 fork 与 exit

- **fork**:把父进程每条 used 的 VMA 拷给子进程,并 `filedup` 增加文件引用。父子各自缺页、各自分配物理页,互不影响。
- **exit**:调用 `mmap_clean` 把所有 VMA 卸载(写回共享脏页、释放页、`fileclose`)。**必须在页表被释放之前做**——否则页表里残留的高地址叶子映射会让 `freewalk` panic。

**几个关键坑**:
- mmap 必须 `filedup`,否则用户 close 后文件被释放,后续缺页读文件就崩(fork_test 覆盖这点)。
- 写回要 `MAP_SHARED` 才做,且不能写过文件末尾(否则平白撑大文件)。
- exit 的清理顺序:先 `mmap_clean` 再释放页表。

---

## 3. 留痕索引

`grep -rn "LAB mmap" kernel/` 可看全部改动。

| 文件 | 改了什么 |
|------|----------|
| `kernel/proc.h` | 新增 `struct vma` + 进程的 `vmas[NVMA]` |
| `kernel/sysfile.c` | `sys_mmap`/`sys_munmap`;`mmap_fault`(缺页);`vma_unmap`/`mmap_clean` |
| `kernel/trap.c` | `usertrap` 加 `scause 13/15` → `mmap_fault` |
| `kernel/proc.c` | `fork` 复制 VMA + filedup;`exit` 调 `mmap_clean` |
| `kernel/defs.h` | 声明 `mmap_fault`/`mmap_clean` |
| `kernel/syscall.h`/`syscall.c`/`user/usys.pl`/`user/user.h` | 注册 `mmap`/`munmap` |
| `Makefile` | 新增 mmap 的 UPROGS(`_mmaptest`) |
| `time.txt` | 耗时 |

> `kernel/fcntl.h` 的 `PROT_*`/`MAP_*` 是课程自带脚手架。

---

## 4. 验证

```sh
make qemu
$ mmaptest      # 所有子测试 + fork_test 应 OK
$ usertests     # 应 ALL TESTS PASSED
# 退出:Ctrl-A X

python3 ./grade-lab-mmap
```

**本次实测:**

```
mmaptest: mmap f / private / read-only / read/write / dirty / not-mapped unmap / two files: OK
mmaptest: fork_test: OK
usertests: OK (67.2s)
Score: 140/140
```

---

## 附:学习增强

### 前置知识(动手前先弄懂)
- 本 lab 几乎用到前面全部:页表(walk/mappages)、缺页(scause 13/15)、文件读写(readi/writei)、fork/exit 生命周期。
- VMA(虚拟内存区)= 一段映射的元信息;物理页用到才分配(懒加载)。
- (通用材料见 master 分支 `reports/术语与概念速查表.md` 第 1、2、5 节。)

### 常见报错与排查
| 现象 | 原因 | 排查 |
|------|------|------|
| `panic: freewalk: leaf` | exit 释放页表前没清干净 mmap 的高地址映射 | exit 里先 `mmap_clean` 再释放页表 |
| 缺页后进程被杀 | va 不在任何 VMA,或 mmap_fault 没找到 | 打印 `r_stval()`,核对 VMA 的 addr/length 区间 |
| close(fd) 后再访问映射崩(fork_test) | mmap 没 `filedup`,文件被释放 | mmap 里 `filedup(f)`;munmap/exit 里对应 `fileclose` |
| MAP_SHARED 改动没写回文件 | munmap 没写回,或写回条件/偏移错 | 只对 MAP_SHARED 写回,偏移 = `v->offset + (a - v->addr)` |
| 文件被平白撑大 | 写回时越过了文件末尾 | 写回长度 clamp 到 `f->ip->size` |

### 易错点自查清单
- [ ] mmap **必须 `filedup`**(映射持有文件引用),munmap/exit 对应 `fileclose`。
- [ ] 缺页 `mmap_fault`:kalloc + 清零 + `readi` 读文件 + 按 prot 设 PTE 权限。
- [ ] munmap 写回**仅 MAP_SHARED**,且**不越过文件末尾**。
- [ ] `exit` 先 `mmap_clean`(写回+解除映射+fileclose),**再**释放页表。
- [ ] fork 复制 VMA 并 `filedup`;父子各自懒加载物理页。
