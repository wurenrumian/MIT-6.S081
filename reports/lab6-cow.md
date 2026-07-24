# Lab 6: Copy-on-Write Fork(cow 分支)——学习报告

> `fork` 会把父进程整个地址空间复制给子进程,但子进程往往紧接着 `exec`,刚复制的东西立刻被丢弃——极大浪费。**写时复制(COW)**让父子先"共享"同一批物理页(只读),直到某一方真正写入时才复制那一页。这是 fork 的经典优化。
>
> 评分:`python3 ./grade-lab-cow` → **Score: 110/110**(含完整 usertests,见文末)。

---

## 0. 心智模型:共享,直到有人要写

```
fork:  父子共享同一批物理页,全部标为【只读 + COW】
        │
        ▼ 任一方尝试写入 → 写缺页(scause 15)
      cowfault: 复制出一份私有页 → 改成可写 → 旧页引用计数 -1
        │
        ▼ 写入落在自己的私有副本上,互不影响
```

支撑它需要两块拼图:
1. **写缺页触发复制**:共享页设为只读,写入自然触发缺页,内核在缺页处理里复制。
2. **物理页引用计数**:一页被多个进程共享,必须知道"还有几个人在用",最后一个释放时才真正回收——否则要么过早释放(悬空)、要么泄漏。

---

## 1. 建议阅读顺序(★ 重点)

1. **`kernel/kalloc.c` 的引用计数**:`kref.count[]` + `kfree`(减到 0 才回收)+ `kalloc`(置 1)+ `kincref`(+1)。这是地基,先看。
2. **`kernel/vm.c` 的 `uvmcopy`**:fork 时怎么把"复制"变成"共享 + 标记 COW"。
3. **`kernel/vm.c` 的 `cowfault`**:写缺页时怎么复制出私有页。全篇核心。
4. **`kernel/trap.c`**:`scause==15` 写缺页分支,调用 `cowfault`。
5. **`kernel/vm.c` 的 `copyout`**:为什么内核写用户内存时也要主动触发 COW。

---

## 2. 逐题讲解

### 2.1 物理页引用计数(`kalloc.c`)

- 新增 `kref.count[PHYSTOP/PGSIZE]`,下标 = 物理地址 / 页大小。
- `kalloc`:新页计数置 1。
- `kfree`:**先减 1**;>0 说明还有人用,直接返回;==0 才真正放回空闲链表。
- `kincref(pa)`:计数 +1(COW 共享一页时调用)。
- `freerange`(启动初始化):先把计数置 1 再 `kfree`,让它顺利归 0 入链。

### 2.2 fork 改为共享(`uvmcopy`)

原本逐页 `kalloc + memmove`;现在:
- 把**父进程**的 PTE 改成 `(*pte & ~PTE_W) | PTE_COW`(去掉可写、打上 COW 标记);
- 子进程用 `mappages` 映射到**同一物理页**,权限同样是只读 + COW;
- `kincref(pa)` 给这页引用计数 +1。

> `PTE_COW` 用 PTE 的第 8 位(RISC-V 规定第 8/9 位是留给软件自用的 RSW 位)。

### 2.3 写时复制 `cowfault`(核心)

处理一次写缺页:
1. 校验:PTE 存在、有效、用户可访问、**且带 COW 标记**。若一个只读页没有 COW 标记却被写 → 真正的非法访问,返回 -1(杀进程)。
2. `kalloc` 一份新页,把旧共享页内容 `memmove` 过去;
3. 清空旧 PTE,`mappages` 把新页映射上去,权限恢复可写、去掉 COW;
4. `kfree` 旧页(引用计数 -1,到 0 才真回收)。

### 2.4 缺页入口(`trap.c`)与内核写(`copyout`)

- **`trap.c`**:`scause==15`(store page fault)分支调用 `cowfault`。读缺页(13)不用管——COW 页本就可读。
- **`copyout`**:内核直接往用户内存写(如 `read()` 的目标缓冲区),**不会触发缺页**,所以要在 `copyout` 里主动判断:若目标是 COW 页,先 `cowfault` 复制再写。
  - **坑**:`copyout` 里调用 `walk` 前必须先判 `va0 < MAXVA`,否则测试故意传的超大坏地址会让 `walk` 直接 panic("walk")。(这正是第一次跑 usertests 时 `test copyout: panic: walk` 的原因。)

---

## 3. 留痕索引

`grep -rn "LAB cow" kernel/` 可看全部改动。

| 文件 | 改了什么 |
|------|----------|
| `kernel/riscv.h` | 定义 `PTE_COW`(位 8) |
| `kernel/kalloc.c` | 引用计数数组 + kfree 减/kalloc 置1/新增 kincref/freerange 置1 |
| `kernel/vm.c` | `uvmcopy` 改共享 + COW;新增 `cowfault`;`copyout` 写前触发 COW(带 MAXVA 保护) |
| `kernel/trap.c` | `usertrap` 加 `scause 15` 写缺页分支 |
| `kernel/defs.h` | 声明 `kincref`、`cowfault` |
| `Makefile` / `time.txt` | 工具链兼容 / 耗时 |

---

## 4. 验证

```sh
make qemu
$ cowtest       # simple/three/file 应全部 ok
$ usertests     # 应 ALL TESTS PASSED
# 退出:Ctrl-A X

python3 ./grade-lab-cow
```

**本次实测:**

```
== Test cowtest: simple == OK
== Test cowtest: three == OK
== Test cowtest: file == OK
== Test usertests: all tests == OK
Score: 110/110
```

---

## 附:学习增强

### 前置知识(动手前先弄懂)
- lazy lab 的缺页处理套路(scause 15 写缺页)。
- PTE 标志位与软件自用位(本 lab 的 `PTE_COW` 用位 8)。
- 物理页引用计数的概念:一页被多个进程共享,最后一个释放才真回收。
- (通用材料见 master 分支 `reports/术语与概念速查表.md` 第 1、2 节。)

### 常见报错与排查
| 现象 | 原因 | 排查 |
|------|------|------|
| `panic: kfree` | 引用计数算错导致重复释放,或释放非法地址 | 检查 kalloc 置1、kfree 减到0才回收、kincref 时机 |
| `usertests copyout: panic: walk` | copyout 里对超大坏地址调用 walk 触发 panic | copyout 检查 COW 前先判 `va0 < MAXVA` |
| 数据被别的进程改乱 | 写时没复制,直接写了共享页 | 确保写缺页(15)走 cowfault 复制;copyout 也要触发 |
| 越写越缺内存 | cowfault 后没释放旧共享页 | 复制并重映射后 `kfree` 旧 pa(引用计数-1) |

### 易错点自查清单
- [ ] `kfree` **先减引用计数**,>0 直接返回,==0 才入空闲链。
- [ ] `freerange` 初始化时先把计数置 1 再 kfree。
- [ ] `uvmcopy`(fork):父子都改成只读+`PTE_COW`,`kincref`。
- [ ] 只处理写缺页(**scause 15**);读缺页不用管(COW 页可读)。
- [ ] `copyout` 里判 COW 前先 `va0 < MAXVA`,否则 walk panic。
- [ ] `cowfault` 里非 COW 的只读页被写 → 返回 -1 杀进程。
