# Lab 2: System calls(syscall 分支)——学习报告

> 本 lab 第一次**进内核加系统调用**。核心不是算法,而是搞懂"一个系统调用从用户程序到内核、再返回,中间要碰哪些文件"。这份报告的重点就是这条链路。
>
> 评分:`python3 ./grade-lab-syscall` → **Score: 35/35**(见文末)。

---

## 0. 心智模型:一个系统调用要经过哪些"关卡"

用户程序里写 `trace(2)`,到内核真正执行,中间的接力棒是这样传的:

```
user/user.h          声明 int trace(int);              ← 用户程序能看到这个函数
user/usys.pl → usys.S  生成汇编桩:li a7, SYS_trace; ecall  ← 把"调用号"放进 a7,触发陷入内核
kernel/syscall.h     #define SYS_trace 22             ← 调用号(用户态和内核约定好的编号)
kernel/syscall.c     syscalls[SYS_trace] = sys_trace  ← 内核按 a7 里的号,查表找到处理函数
kernel/sysproc.c     sys_trace() 真正干活            ← 用 argint/argaddr 取参数,做事,返回值放 a0
```

**记住这条链**:加任何一个新系统调用,都要动 `user.h`、`usys.pl`、`syscall.h`、`syscall.c`、`sysproc.c` 这 5 个地方(有的还要动 `proc.h/proc.c`)。少改一个就会编译错或调用失败。

关键辅助函数(都在 `kernel/syscall.c`,内核取用户参数全靠它们):
- `argint(n, &x)` 取第 n 个整数参数;
- `argaddr(n, &p)` 取第 n 个指针参数;
- `argstr / fetchstr` 取字符串。
- 内核**不能直接读写用户指针**,要用 `copyin`/`copyout` 经过进程页表——这是内核/用户内存隔离,本 lab 的 sysinfo 会用到。

---

## 1. 建议阅读顺序(★ 重点)

1. **先读 `kernel/syscall.c` 的 `syscall()` 函数**(约 132 行)——这是所有系统调用的总入口,看它怎么用 `a7` 查表分发。看懂它,整个机制就通了。
2. **对照上面那条"接力链",把 `sleep` 这个已有调用从头到尾追一遍**(user.h → usys.pl → syscall.h → syscall.c 表 → sysproc.c 的 `sys_sleep`)。这是"临摹",照着它加新调用最稳。
3. **读本 lab 的 trace**:重点在 `kernel/syscall.c` 里我加的三处(extern 声明、`syscalls[]`/`syscall_names[]` 表、`syscall()` 里的打印),以及 `sys_trace` 存掩码、`fork` 继承掩码。
4. **读本 lab 的 sysinfo**:`kalloc.c` 的 `freemem()`、`proc.c` 的 `procnum()`、`sysproc.c` 的 `sys_sysinfo()`(注意 `copyout` 那一步)。

---

## 2. 逐题讲解

### 2.1 trace(系统调用跟踪)

- **题目**:`trace(mask)` 打开跟踪;之后本进程每次系统调用返回时,若 `mask` 的第 i 位为 1(i=调用号),就打印 `<pid>: syscall <名字> -> <返回值>`。fork 出的子进程也要继承。
- **思路 / 改动**:
  1. `struct proc` 加一个字段 `trace_mask` 存掩码(`kernel/proc.h`);
  2. `sys_trace` 把参数写进 `myproc()->trace_mask`(`kernel/sysproc.c`);
  3. **`fork()` 里 `np->trace_mask = p->trace_mask;`** —— 这样子进程才会被跟踪(`kernel/proc.c`);
  4. `syscall()` 执行完调用后,检查 `trace_mask & (1<<num)`,命中就打印(`kernel/syscall.c`);
  5. 加一张 `syscall_names[]` 把调用号翻译成名字(`kernel/syscall.c`)。
- **关键点/坑**:
  - 打印必须放在**调用执行之后**,否则拿不到返回值。
  - 子进程继承掩码是本题最容易漏的一步(`trace 2 usertests forkforkfork` 就靠它)。
  - `freeproc` 里把 `trace_mask` 清零,防止进程槽复用时"串味"。

### 2.2 sysinfo(收集系统信息)

- **题目**:`sysinfo(&info)` 填两个字段:`freemem`=空闲内存字节数,`nproc`=在用进程数。
- **思路 / 改动**:
  1. `kalloc.c` 加 `freemem()`:遍历空闲页链表 `kmem.freelist` 数节点数 × `PGSIZE`;
  2. `proc.c` 加 `procnum()`:遍历 `proc[]` 数状态非 `UNUSED` 的槽;
  3. `sysproc.c` 加 `sys_sysinfo()`:填一个内核局部 `struct sysinfo`,再 `copyout` 到用户地址;
  4. `defs.h` 声明 `freemem`/`procnum`,让跨文件调用能编译。
- **关键点/坑**:
  - **必须用 `copyout` 写用户指针**,不能 `*(struct sysinfo*)addr = info`——用户地址在另一套页表里。地址非法时 `copyout` 返回 -1,正好满足测试"传坏指针要失败"。
  - 遍历空闲链表和进程表都要**持锁**,否则并发下会读到坏数据。

---

## 3. 留痕索引

所有改动都带 `[6.S081 LAB syscall]` 标记,可 `grep -rn "LAB syscall" kernel/ user/` 全量查看。

| 文件 | 改了什么 |
|------|----------|
| `kernel/syscall.h` | 新增 `SYS_trace(22)`、`SYS_sysinfo(23)` 两个调用号 |
| `user/user.h` | 声明 `trace()`、`sysinfo()`;前向声明 `struct sysinfo` |
| `user/usys.pl` | 为两个调用生成用户态汇编桩 |
| `kernel/proc.h` | `struct proc` 加字段 `trace_mask` |
| `kernel/proc.c` | `fork` 继承掩码;`freeproc` 清掩码;新增 `procnum()` |
| `kernel/sysproc.c` | 新增 `sys_trace()`、`sys_sysinfo()`;引入 `sysinfo.h` |
| `kernel/syscall.c` | extern 声明、`syscalls[]` 加两项、新增 `syscall_names[]`、`syscall()` 里打印跟踪 |
| `kernel/kalloc.c` | 新增 `freemem()` |
| `kernel/defs.h` | 声明 `freemem()`、`procnum()` |
| `Makefile` | `ifeq ($(LAB),syscall)` 块注册 `_trace _sysinfotest` |
| `time.txt` | 评分脚本要求 |

---

## 4. 验证

```sh
make qemu
$ trace 32 grep hello README     # 只跟踪 read(号 5,1<<5=32)
$ trace 2147483647 grep hello README   # 跟踪全部
$ sysinfotest
# 退出:Ctrl-A X

python3 ./grade-lab-syscall
```

**本次实测:**

```
== Test trace 32 grep == trace 32 grep: OK (2.8s)
== Test trace all grep == trace all grep: OK (0.5s)
== Test trace nothing == trace nothing: OK (1.0s)
== Test trace children == trace children: OK (8.5s)
== Test sysinfotest == sysinfotest: OK (1.0s)
== Test time == time: OK
Score: 35/35
```

---

## 附:学习增强

### 前置知识(动手前先弄懂)
- 一个系统调用从用户到内核的**完整链路**(要改的 5 处):`user.h` → `usys.pl` → `syscall.h` → `syscall.c` → `sys_*`。
- 内核不能直接读写用户指针,要用 `copyin`/`copyout` 经过进程页表。
- `struct proc` 是每个进程的内核态记录(本 lab 给它加了 `trace_mask`)。
- (通用材料见 master 分支 `reports/术语与概念速查表.md` 第 6 节。)

### 常见报错与排查
| 现象 | 原因 | 排查 |
|------|------|------|
| `unknown sys call NN` | 调用号没进 `syscalls[]` 表,或号对不上 | 检查 syscall.h 的号 与 syscall.c 表、usys.pl 三处一致 |
| 链接 `undefined reference to sys_xxx` | 忘了 `extern uint64 sys_xxx(void);` 或没写实现 | 在 syscall.c 加 extern,在 sysproc.c 写实现 |
| `trace 2 usertests forkforkfork` 子进程不打印 | `fork` 没把 `trace_mask` 复制给子进程 | 在 proc.c 的 fork 里加 `np->trace_mask = p->trace_mask;` |
| sysinfotest FAIL | freemem/nproc 算错,或没用 copyout 写回 | 遍历空闲链/进程表要持锁;必须 `copyout` 到用户地址 |

### 易错点自查清单
- [ ] 加系统调用的 **5 处**一处都不能漏。
- [ ] `trace` 的打印要放在**系统调用执行之后**(才拿得到返回值)。
- [ ] 子进程要**继承** trace_mask(fork 里复制)。
- [ ] `sysinfo` 用 **copyout** 写用户指针,不能 `*(struct sysinfo*)addr = ...`。
- [ ] 遍历 `kmem.freelist` / `proc[]` 统计时要**持对应的锁**。
