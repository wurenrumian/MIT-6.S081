# Lab 1: Xv6 and Unix utilities(util 分支)——学习报告

> 这份报告是"陪你读代码"的向导。它不只告诉你答案,更告诉你**按什么顺序看、每段代码在教你什么、哪里最容易踩坑**。配合每个源文件顶部的横幅注释和 `// 学习:` 行内注释一起看。
>
> 评分结果:`python3 ./grade-lab-util` → **Score: 100/100**(见文末)。

---

## 0. 这个 lab 在学什么(心智模型)

Lab 1 不改内核,只写**用户程序**。目标是让你熟悉 xv6 提供的一小套系统调用,建立三个最基础的概念:

| 概念 | 一句话 | 本 lab 哪题在练 |
|------|--------|----------------|
| **进程** | 一个正在运行的程序;`fork()` 能把它一分为二 | pingpong、primes、xargs |
| **管道(pipe)** | 进程间的"单向水管",一端写一端读,读空会阻塞 | pingpong、primes |
| **文件与目录** | 目录也是文件,里面装着一条条目录项 | find |
| **exec** | 用另一个程序替换当前进程的内存镜像 | xargs |

xv6 用户程序能调用的所有函数,都列在 **`user/user.h`** 里——遇到不认识的函数先去那查。系统调用(如 `fork`/`pipe`/`open`)真正的实现在内核 `kernel/` 下,想深入可以顺藤摸瓜。

---

## 1. 建议阅读顺序(★ 这是本报告的重点)

按"从易到难、概念层层叠加"的顺序读,效果最好:

1. **先读 `user/ls.c`(仓库自带,不用你写)** —— 它是理解 `find` 的模板,教你怎么遍历一层目录。
2. **`user/sleep.c`** —— 最简单。学会:`main(argc, argv)` 取参数、`atoi`、系统调用、`exit`。
3. **`user/pingpong.c`** —— 学会:`pipe` + `fork` + `read/write` 做进程间通信,理解"read 阻塞 = 天然同步"。
4. **`user/find.c`** —— 在 `ls.c` 基础上加"递归下钻",顺便复习文件系统。重点看为什么要跳过 `.` 和 `..`。
5. **`user/primes.c`** —— 本 lab 最难。把 pipe+fork 用到极致,搭一条"素数筛流水线"。**建议先在纸上画进程流水线图**再看代码。
6. **`user/xargs.c`** —— 综合:读 stdin 分行 + `fork/exec` 跑外部命令,正好把前面所有知识串起来。

> 每个源文件**顶部的横幅注释**里,还各自写了"这一题内部该按什么顺序读"。

---

## 2. 逐题讲解

### 2.1 sleep(`user/sleep.c`)

- **题目**:`sleep n` 让程序暂停 n 个 tick。
- **思路**:参数是字符串,`atoi` 转成整数,调 `sleep()` 系统调用。
- **关键点**:
  - `argc` 包含程序名本身,所以 `sleep 10` 时 `argc==2`。
  - 结束必须 `exit()`,**不能 `return`**(xv6 用户程序没有 C 运行时收尾)。
  - 错误信息写 `fprintf(2, ...)`(fd 2 = stderr)。

### 2.2 pingpong(`user/pingpong.c`)

- **题目**:父子进程用管道来回传 1 字节,各自打印 `<pid>: received ping/pong`。
- **思路**:管道是单向的,所以**开两根**:`p2c`(父→子)、`c2p`(子→父)。
- **关键点**:
  - `fork()` **一次调用、返回两次**:父进程里返回子 pid,子进程里返回 0——靠返回值区分身份。
  - 用不到的管道端口要尽早 `close`,否则可能读不到 EOF 而卡死。
  - 父进程 `wait(0)` 收尸,避免僵尸进程。

### 2.3 find(`user/find.c`)

- **题目**:`find <dir> <name>` 递归查找同名文件,打印完整路径。
- **思路**:几乎就是"会递归的 `ls`"。目录是文件,`read` 出一条条 `struct dirent` 即可遍历。
- **关键点(最经典的坑)**:
  - **必须跳过 `.` 和 `..`**,否则会无限递归自己和父目录,直接爆炸。
  - 拼子路径要自己补 `/` 和字符串结束符 `\0`。
  - 比较的是"最后一段文件名"(`fmtname`),不是整条路径。

### 2.4 primes(`user/primes.c`)——本 lab 最难

- **题目**:用 pipe+fork 实现并发素数筛,打印 2..35 的素数。
- **核心思想**:每个素数配一个进程,排成流水线:

  ```
  喂料机 → [筛2] → [筛3] → [筛5] → [筛7] → ...
  ```

  每个进程:①读到的**第一个数必是素数**→打印;②之后每个数,不能被自己这个素数整除就转发给下游,能整除就丢;③第一次要转发时才 `fork` 出下游进程。
- **为什么对**:每个进程滤掉自己素数的所有倍数,能流到下游的第一个数必然是下一个素数,层层递推全是素数。
- **关键点/坑**:
  - `close` 的时机是生死线:父 fork 完要关掉自己那份下游读端;上游结束后要关下游写端,下游才能读到 EOF 链式收尾。
  - 递归发生在**不同进程**里,所以不会撑爆单进程的栈。

### 2.5 xargs(`user/xargs.c`)

- **题目**:把 stdin 的每一行当额外参数,追加到命令后执行。`find . b | xargs grep hello` → 对每行执行 `grep hello <行>`。
- **思路**:xargs 自己不实现 grep,只是**组装参数再 exec**。新命令 = `[原命令+自带参数] + [读到的这一行]`。
- **关键点**:
  - `exec` 的参数数组 `argv[]` **必须以 `0` 结尾**。
  - `exec` 成功不返回;返回了就是失败,要报错 `exit`。
  - `fork→子 exec→父 wait` 就是 shell 跑命令的骨架。

---

## 3. 留痕索引(改了/新增了哪些地方)

本 lab 全部是**新增用户程序**,加上一处 Makefile 注册。可以用 `grep -rn "学习:" user/` 一次性看到所有行内讲解点。

| 文件 | 说明 |
|------|------|
| `user/sleep.c` | 新增。含横幅 + 行内 `// 学习:` 讲解 |
| `user/pingpong.c` | 新增 |
| `user/primes.c` | 新增(重点篇,含流水线原理) |
| `user/find.c` | 新增(参考 `user/ls.c`) |
| `user/xargs.c` | 新增 |
| `Makefile` | `UPROGS` 列表新增 `_sleep _pingpong _primes _find _xargs` 五项 |
| `time.txt` | 新增(评分脚本要求,填做题耗时的小时数) |

> 环境相关的改动(`kernel/start.c`、`kernel/riscv.h`、`Makefile` 的 `-Wno-error=*`)属于**新工具链兼容补丁**,不是本 lab 的题目内容,见仓库根目录 `newer-toolchain-compat.patch` 和 `使用指南.md`。

---

## 4. 如何自己验证

```sh
# 交互式手动试
make qemu
# 进入 xv6 后:
$ sleep 10
$ pingpong
$ primes
$ echo > x ; find . x
$ sh < xargstest.sh
# 退出 QEMU:Ctrl-A 再按 X

# 一键跑官方评分(本机 python 叫 python3)
python3 ./grade-lab-util
```

**本次实测评分输出:**

```
== Test sleep, no arguments == sleep, no arguments: OK (3.1s)
== Test sleep, returns == sleep, returns: OK (1.0s)
== Test sleep, makes syscall == sleep, makes syscall: OK (0.9s)
== Test pingpong == pingpong: OK (1.0s)
== Test primes == primes: OK (1.0s)
== Test find, in current directory == find, in current directory: OK (1.0s)
== Test find, recursive == find, recursive: OK (1.5s)
== Test xargs == xargs: OK (0.6s)
== Test time == time: OK
Score: 100/100
```

---

## 附:学习增强

### 前置知识(动手前先弄懂)
- C 的命令行参数:`main(int argc, char *argv[])`,`argc` 含程序名本身。
- 三个基础系统调用的语义:`fork`(一次调用返回两次)、`exec`(替换镜像)、`pipe`(单向管道)。
- 文件描述符约定:0=stdin、1=stdout、2=stderr。
- (通用材料见 master 分支 `reports/术语与概念速查表.md` 第 3、6 节。)

### 常见报错与排查
本 lab 是用户程序,一般不触发内核 panic,常见的是逻辑卡死或输出不对:

| 现象 | 原因 | 排查 |
|------|------|------|
| `primes` 卡住不退出 | 管道用不到的端口没 close,读不到 EOF | 检查每个 fork 后父/子是否把多余的读/写端都关了 |
| `find` 无限递归 / 爆栈 | 没跳过目录项 `.` 和 `..` | 递归前必须 `strcmp(name,".")`/`".."` 跳过 |
| `exec xxx failed` | 程序没注册进 Makefile 的 `UPROGS` | 在 UPROGS 列表加 `$U/_xxx` |
| 输出多/少一行 | pingpong/primes 的打印格式或时机不对 | 对照评分脚本的正则(如 `prime N`) |

### 易错点自查清单
- [ ] 用户程序结束用 `exit()`,**不能 `return`**。
- [ ] 错误信息写 `fprintf(2, ...)`(stderr),正常输出写 stdout。
- [ ] 管道:fork 后**及时 close 用不到的端口**,否则死锁或读不到 EOF。
- [ ] `find`:跳过 `.` 与 `..`;拼子路径记得补 `/` 和 `\0`。
- [ ] `xargs`:传给 `exec` 的 argv 数组**必须以 0 结尾**;exec 成功不返回。
