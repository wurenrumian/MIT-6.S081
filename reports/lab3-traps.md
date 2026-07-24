# Lab 3: Traps(traps 分支)——学习报告

> 本 lab 的主题是**陷入(trap)**:系统调用、异常、中断三种情况下,CPU 如何从用户态"掉进"内核、内核处理完又如何返回。理解 trapframe(保存用户寄存器的地方)是关键。
>
> 评分:`python3 ./grade-lab-traps` → **Score: 85/85**(见文末)。

---

## 0. 心智模型:一次 trap 的来龙去脉

用户程序无论是主动 `ecall`(系统调用)还是被动被时钟中断打断,CPU 都会跳到内核的统一入口,最终进入 `kernel/trap.c` 的 **`usertrap()`**。流程:

```
用户态运行
  │  ecall / 时钟中断 / 缺页等
  ▼
trampoline.S  ── 保存全部寄存器到 p->trapframe,切到内核栈 ──▶ usertrap()
                                                              │ 判断 scause:
                                                              │  ==8  系统调用 → syscall()
                                                              │  ==时钟 → which_dev=2
                                                              │  其它  异常
                                                              ▼
                                              usertrapret() ── trampoline.S 还原 trapframe ──▶ 回用户态
```

**trapframe(`p->trapframe`)是全篇核心**:它是一页内存,进内核时保存用户的 32 个寄存器 + epc(用户 PC)。内核想"篡改用户接下来干什么",改 trapframe 就行——alarm 就是这么干的。

---

## 1. 建议阅读顺序(★ 重点)

1. **先通读 `kernel/trap.c` 的 `usertrap()`**(约 37 行)——三种 trap 的分派中心,看它怎么用 `r_scause()` 区分系统调用 / 中断 / 异常。
2. **读 `p->trapframe` 的定义(`kernel/proc.h` 顶部的 `struct trapframe`)**——知道里面存了哪些寄存器(epc、ra、sp、a0…),后面 backtrace 和 alarm 都要用。
3. **backtrace**:`kernel/printf.c` 的 `backtrace()` + `kernel/riscv.h` 的 `r_fp()`。先在纸上画一个栈帧,理解 `fp-8`=返回地址、`fp-16`=上一帧 fp。
4. **alarm**:按"用户 → 内核 → 定时中断 → 处理函数 → sigreturn"的顺序读:
   `user/alarmtest.c`(用法)→ `sys_sigalarm`(登记)→ `trap.c` 里的触发逻辑 → `sys_sigreturn`(还原现场)。

---

## 2. 逐题讲解

### 2.1 answers-traps.txt(RISC-V 汇编,书面题)

阅读 `user/call.asm`(由 `user/call.c` 编译反汇编而来)回答关于寄存器约定、函数内联、返回地址、小端序的问题。答案见 `answers-traps.txt`,每题都标了依据的汇编行。**要点**:参数走 a0~a7;编译器会内联小函数;`ra` 存 jalr 的下一条指令地址;RISC-V 是小端。

### 2.2 backtrace(打印内核调用栈)

- **题目**:实现 `backtrace()`,打印当前内核调用链上每一层的返回地址。
- **原理**:RISC-V 每个栈帧固定布局——
  - `*(fp-8)` = 本函数的返回地址(调用者的下一条指令);
  - `*(fp-16)` = 调用者的帧指针 fp。
  沿着 `fp-16` 逐层上跳即可还原调用链。
- **改动**:
  - `riscv.h` 加 `r_fp()` 读 s0/fp 寄存器;
  - `printf.c` 加 `backtrace()`,循环打印;
  - `defs.h` 声明;`sys_sleep` 里调用它(bttest 通过 `sleep(1)` 触发)。
- **何时停**:xv6 内核栈只有一页,用 `PGROUNDUP(fp)` 求出这页顶端,`fp` 到顶即栈底。

### 2.3 alarm(周期性报警 sigalarm / sigreturn)——本 lab 重点

- **题目**:`sigalarm(n, handler)` 让内核每过 n 个时钟中断,就"顺路"让本进程执行一次用户函数 `handler`;`handler` 结束时调用 `sigreturn()` 恢复现场。
- **三步机制**:
  1. **登记**(`sys_sigalarm`):把 n 和 handler 存进 `struct proc`;
  2. **触发**(`trap.c` 的 `which_dev==2` 分支):每次时钟中断计数 +1,到达 n 且**当前没有正在运行的 handler**时:
     - 把 `p->trapframe` 整个存进 `p->alarm_tf`(**保存现场**);
     - 把 `p->trapframe->epc` 改成 handler 地址——这样返回用户态时会先执行 handler;
     - 置 `alarm_running=1` 防止重入(test2 靠它)。
  3. **还原**(`sys_sigreturn`):`*p->trapframe = p->alarm_tf` 把寄存器全部还原,`alarm_running=0`。
- **两个最容易翻车的坑**:
  - **防重入**:handler 还没返回时不能再次触发(否则 test2 失败),用 `alarm_running` 标志。
  - **sigreturn 的返回值**:`syscall()` 会用系统调用返回值覆盖 `trapframe->a0`。所以 `sys_sigreturn` 必须 `return p->trapframe->a0`(还原后的 a0),否则会破坏被中断程序的 a0 寄存器,test1 就会因寄存器不一致而失败。

---

## 3. 留痕索引

所有改动带 `[6.S081 LAB traps` 标记,`grep -rn "LAB traps" kernel/` 可全量查看。

| 文件 | 改了什么 |
|------|----------|
| `kernel/riscv.h` | 新增 `r_fp()` 读帧指针 |
| `kernel/printf.c` | 新增 `backtrace()` |
| `kernel/defs.h` | 声明 `backtrace()` |
| `kernel/sysproc.c` | `sys_sleep` 调 `backtrace`;新增 `sys_sigalarm`/`sys_sigreturn` |
| `kernel/proc.h` | `struct proc` 加 5 个 alarm 字段(含保存现场用的 `alarm_tf`) |
| `kernel/proc.c` | `allocproc` 里初始化 alarm 字段 |
| `kernel/trap.c` | `usertrap` 时钟中断分支里加报警触发逻辑 |
| `kernel/syscall.h` / `syscall.c` / `user/usys.pl` / `user/user.h` | 注册 `sigalarm`/`sigreturn` 两个系统调用 |
| `Makefile` | traps 块补上 `_alarmtest` |
| `answers-traps.txt` / `time.txt` | 书面题答案 / 耗时 |

---

## 4. 验证

```sh
make qemu
$ bttest        # 看是否打印 3 个 0x8000... 返回地址
$ alarmtest     # test0/1/2 应全部 passed
# 退出:Ctrl-A X

python3 ./grade-lab-traps    # 含 usertests,约需 1 分钟
```

**本次实测:**

```
== Test answers-traps.txt == answers-traps.txt: OK
== Test backtrace test == backtrace test: OK (3.7s)
== Test running alarmtest == (2.9s)
== Test   alarmtest: test0 == OK
== Test   alarmtest: test1 == OK
== Test   alarmtest: test2 == OK
== Test usertests == usertests: OK (55.1s)
== Test time == time: OK
Score: 85/85
```

---

## 附:学习增强

### 前置知识(动手前先弄懂)
- trap 的三种来源(系统调用/中断/异常)与 `trap.c: usertrap` 的分派。
- `p->trapframe` 里保存了用户的 32 个寄存器 + `epc`(用户 PC)。
- RISC-V 调用约定:栈帧里 `fp-8`=返回地址、`fp-16`=上一层 fp;`ra/sp/s0-s11` 是被调用者保存寄存器。
- (通用材料见 master 分支 `reports/术语与概念速查表.md` 第 2 节。)

### 常见报错与排查
| 现象 | 原因 | 排查 |
|------|------|------|
| backtrace 打印的地址不对/翻译不到源码 | fp 起点或 `fp-8/fp-16` 偏移用错 | 用 `addr2line -e kernel/kernel 0x地址` 验证;确认停止条件 `PGROUNDUP(fp)` |
| alarm test1 失败(寄存器不一致) | `sigreturn` 没还原全部寄存器,或返回值覆盖了 a0 | `*p->trapframe = 保存的现场`,并 `return p->trapframe->a0` |
| alarm test2 失败(handler 被调多次) | 没做防重入 | 触发时置 `alarm_running=1`,sigreturn 里清 0 |
| alarm 完全不触发 | 没在时钟中断分支累加计数并改 epc | 在 usertrap 的 `which_dev==2` 分支加逻辑 |

### 易错点自查清单
- [ ] `sys_sigreturn` 必须 `return p->trapframe->a0`(还原后的 a0),否则破坏被中断程序的 a0。
- [ ] alarm **防重入**:handler 没返回前不能再次触发(`alarm_running` 标志)。
- [ ] 触发时要**保存整个 trapframe**,并把 `epc` 改成 handler 地址。
- [ ] backtrace 停止条件:fp 到达所在页顶端(`PGROUNDUP(fp)`)。
- [ ] fork 出的子进程 alarm 状态在 allocproc 里已清零,别忘。
