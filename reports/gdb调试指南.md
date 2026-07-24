# xv6 gdb 调试实战指南

> 做 lab 卡住时,与其盯着代码干想,不如用 gdb 把内核**停下来、看清楚**:此刻在哪一行、寄存器/页表/进程结构里是什么值。这份指南教你怎么真正上手调 xv6。
>
> 配合仓库根目录 `使用指南.md`(环境说明)一起看。

---

## 0. 心智模型:QEMU 跑内核,gdb 远程连上去

xv6 内核跑在 QEMU 模拟的 RISC-V 机器里,不是本机程序,所以不能直接 `gdb kernel`。做法是:
- QEMU 以"**等待调试器**"模式启动,并开一个调试端口;
- 本机的 `riscv64-unknown-elf-gdb` 通过这个端口远程连进去。

```
终端A:  make qemu-gdb        ← 启动 QEMU,停在开机第一条指令等你
终端B:  riscv64-unknown-elf-gdb   ← 连上去,下断点、单步、看变量
```

---

## 1. 起步:两个终端联调

**终端 A**(在仓库目录):
```sh
make qemu-gdb
# 输出类似: *** Now run 'gdb' in another window.
```

**终端 B**(同一目录):
```sh
riscv64-unknown-elf-gdb
# 本仓库带 .gdbinit,会自动连上 QEMU 并加载符号(~/.gdbinit 已信任本仓库)
# 若提示 auto-load 被拒,按提示把该目录加进 ~/.gdbinit 的 add-auto-load-safe-path
```

> 若 `riscv64-unknown-elf-gdb` 不存在,用 `gdb-multiarch` 或 Homebrew 装的名字;`.gdbinit` 里已设 `target remote`。

退出:gdb 里 `quit`;QEMU 里 `Ctrl-A` 再 `X`。

---

## 2. 最常用的 10 个命令

| 命令(缩写) | 作用 |
|------|------|
| `break 位置`(`b`) | 下断点。位置可以是 `b syscall`、`b vm.c:123`、`b *0x80001234` |
| `continue`(`c`) | 继续运行,直到下一个断点 |
| `next`(`n`) | 单步,**不进**函数 |
| `step`(`s`) | 单步,**进入**函数 |
| `stepi`(`si`) | 单步一条**汇编指令**(调 trampoline/swtch 这种汇编时用) |
| `finish` | 运行到当前函数返回 |
| `backtrace`(`bt`) | 打印调用栈(卡在哪层一目了然) |
| `print 表达式`(`p`) | 打印变量/表达式,如 `p p->pid`、`p/x *pte` |
| `x/格式 地址` | 查看内存,如 `x/4x 0x80000000`、`x/s addr`(字符串) |
| `info registers`(`i r`) | 看所有寄存器(sepc、scause、a0…) |

**下条件断点**(只在特定进程/情况停):
```
b vm.c:100 if p->pid == 3
```

---

## 3. xv6 专用调试招式

### 看当前进程
```
p *myproc()          # 但 myproc() 需要在进程上下文;更稳的是:
p proc[0]            # 直接看进程表第 0 项
p/x proc[1].pagetable
p proc[1].name
```

### 断在系统调用上
```
b syscall            # 每次系统调用都停
# 停下后:
p num                # 当前系统调用号
p p->trapframe->a0   # 第一个参数 / 返回值
```

### 看陷入现场(缺页、异常调试神器)
发生异常时(lazy/cow/mmap 常需要):
```
i r                  # 看 scause(13=读缺页,15=写缺页,8=系统调用,其它见速查表)
p/x r_stval()        # 出错的虚拟地址(缺页时最关键)
p/x p->trapframe->epc # 出错时的用户 PC
```

### 打印一棵页表(手动 walk)
pgtbl lab 里你会写 `vmprint`;调试时也可以手动看:
```
# PTE 里:PTE2PA(pte) = (pte >> 10) << 12 是物理地址;低 10 位是标志
p/x ((uint64*)0x87f6e000)[0]    # 顶层页表第 0 项
```

### 汇编级调试(swtch / trampoline)
上下文切换、trap 进出是纯汇编,用 `si` 单步,配合 `layout asm`(TUI 汇编视图)。

---

## 4. 看懂常见 panic,并快速定位

内核 panic 会打印一条消息。**先看消息,再对号入座**:

| panic 消息 | 十有八九的原因 | 怎么查 |
|------------|----------------|--------|
| `panic: remap` | 往一个已映射的虚拟地址又 mappages 了 | 检查是否重复映射;pgtbl/mmap 里常见。改成先清 PTE 再 map |
| `panic: freewalk: leaf` | 释放页表时还有**叶子映射没解除** | mmap/pgtbl:exit/free 前没把所有用户/映射页 uvmunmap 干净 |
| `panic: uvmunmap: not mapped` | 释放一个从未映射的页 | lazy:惰性页从没缺页分配过,uvmunmap 要改成"跳过未映射" |
| `panic: kfree` | 释放的地址不合法(非页对齐/越界/重复) | 引用计数(cow/lock)算错,或 double-free |
| `panic: kerneltrap` | **内核态**发生了意外异常(常是解引用坏指针) | `i r` 看 scause/sepc;用 `kernel.asm` 把 sepc 翻译成源码行 |
| `usertrap(): unexpected scause` | 用户态发生了你没处理的异常 | 看 scause:该在 usertrap 里加分支(lazy/cow/mmap 的缺页) |
| 卡死 / 无输出 | 死锁,或管道/环没关端口读不到 EOF | `Ctrl-C` 进 gdb `bt` 看卡在哪把锁/哪个 read |

### 用 kernel.asm / kernel.sym 把地址翻译成源码
panic 打印的 `sepc=0x80001abc` 是个地址。想知道它是哪一行:
```sh
# 方法1:在 kernel.asm 里搜这个地址(它是反汇编+源码交织的)
grep -n "80001abc" kernel/kernel.asm

# 方法2:addr2line
riscv64-unknown-elf-addr2line -e kernel/kernel 0x80001abc
```
（backtrace lab 打印的返回地址,也用这个方法定位。）

---

## 5. 每个 lab 的调试切入点

| Lab | 卡住时先断在 / 先看 |
|-----|--------------------|
| syscall | `b sys_trace` / `b syscall`,看 `num`、`p->trapframe->a0` |
| traps | `b usertrap`,看 scause;alarm 看 `p->trapframe`;backtrace 看 `r_fp()` |
| pgtbl | `b vmprint`;`b kvmpa`;remap/leaf panic 按上表查 |
| lazy | `b lazy_alloc`,看 `r_stval()`、`p->sz`、`p->trapframe->sp` |
| cow | `b cowfault`,看 PTE 的 COW 位、引用计数 |
| thread | `layout asm` + `si` 单步 `thread_switch`,看 sp/ra 是否正确切换 |
| lock | 死锁时 `Ctrl-C` 后 `bt`;看哪把锁 acquire 卡住 |
| fs | `b bmap`,看 bn 落在直接/一级/二级哪个分支 |
| mmap | `b mmap_fault`,看命中哪条 VMA;freewalk panic 查 exit 清理 |
| net | `b e1000_transmit` / `b e1000_recv`,看 DD 位、TDT/RDT |

---

## 6. 小贴士

- **改完代码要重新 `make`**;gdb 里符号对不上,`quit` 重连即可。
- 加临时 `printf("DEBUG: x=%d\n", x);` 调试也完全可行,xv6 内核 printf 随时能用——很多时候比 gdb 更快。
- 想在某处停,但那里没函数名:先 `grep` 到 `kernel.asm` 里的地址,`b *0x地址`。
- 死循环/卡死:`Ctrl-C` 打断到 gdb,`bt` + `info registers` 看现场。
