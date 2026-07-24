# Lab 9: File system(fs 分支)——学习报告

> 两个任务:①给 inode 加**二级间接块**,让单个文件能大得多;②实现**符号链接(symlink)**。核心是理解 xv6 的磁盘布局:inode 如何用"直接/间接块"索引数据。
>
> 评分:`python3 ./grade-lab-fs` → **Score: 100/100**(含完整 usertests,见文末)。

---

## 0. 心智模型:inode 怎么找到文件的数据块

一个文件的数据散落在磁盘各处,inode 的 `addrs[]` 数组负责记录"第几块数据在磁盘的哪个块号"。原版 xv6:

```
addrs[0..11]  ── 12 个"直接块":直接存数据块号
addrs[12]     ── 1 个"一级间接块":指向一个块,那个块里存 256 个数据块号
→ 单文件最多 12 + 256 = 268 块
```

本 lab 把它扩展成支持二级间接,并新增符号链接这种特殊文件。

---

## 1. 建议阅读顺序(★ 重点)

1. **`kernel/fs.h`**:先看 inode(`dinode`)的 `addrs[]` 和 NDIRECT/NINDIRECT 宏,建立"直接块/间接块"的概念。
2. **`kernel/fs.c` 的 `bmap`**:核心函数——"文件第 bn 块 → 磁盘块号"的翻译。先读懂原有的直接块、一级间接分支,再看新增的二级间接分支。
3. **`kernel/fs.c` 的 `itrunc`**:删文件时怎么把所有块(含各级间接块)释放干净——和 bmap 一一对应。
4. **符号链接**:`sys_symlink`(建链接)+ `sys_open` 里的跟随逻辑。

---

## 2. 逐题讲解

### 2.1 大文件:二级间接块(bigfile 40 分)

- **新布局**:11 直接 + 1 一级间接 + 1 二级间接。
  - 一级间接块:存 256 个数据块号;
  - **二级间接块**:存 256 个"一级间接块"的块号,每个一级间接块又存 256 个数据块号 → 256×256 = 65536 块。
  - `MAXFILE = 11 + 256 + 65536 = 65803` 块(正是 bigfile 期望写入的块数)。
- **改动**:
  - `fs.h` / `file.h`:`NDIRECT 12→11`,新增 `NDINDIRECT`;`addrs[NDIRECT+1]→addrs[NDIRECT+2]`(多一个二级间接槽位)。
  - `bmap`:新增二级间接分支——**两跳**:`bn / NINDIRECT` 选二级间接块里的哪个一级间接块,`bn % NINDIRECT` 选那个一级间接块里的哪个数据块;每层地址为 0 就 balloc 分配并 log_write。
  - `itrunc`:对称地遍历两层,把所有数据块、一级间接块、二级间接块全部 bfree。

### 2.2 符号链接(symlinktest 40 分)

- **`symlink(target, path)`**(`sys_symlink`):在 path 处 `create` 一个 **T_SYMLINK** 类型的 inode,把目标路径字符串 `target` 用 `writei` 写进它的数据区。target 不必存在(允许悬空链接)。
- **`open` 跟随**(`sys_open`):打开的若是符号链接、且没带 `O_NOFOLLOW`,就循环跟随:`readi` 读出目标路径 → `namei` 找到目标 inode → 若还是符号链接就继续。用**深度上限 10** 检测环(a→b→a)或链过长,超了返回 -1。
- **配套**:新增 `T_SYMLINK`(stat.h)、`O_NOFOLLOW`(fcntl.h)、`symlink` 系统调用(号 22)。

**关键点/坑**:
- 跟随循环里每换一个 inode 都要先 `iunlockput` 旧的、再 `ilock` 新的,避免锁泄漏/死锁。
- 目标路径按定长 `MAXPATH` 存/读,读回简单;悬空链接(namei 失败)要优雅返回 -1。
- **Makefile 要把 `_symlinktest` 加进 fs 的 UPROGS**,否则测试程序根本没编译进文件系统(第一次跑就是 `exec symlinktest failed`)。

---

## 3. 留痕索引

`grep -rn "LAB fs" kernel/` 可看全部改动。

| 文件 | 改了什么 |
|------|----------|
| `kernel/fs.h` | NDIRECT 12→11,新增 NDINDIRECT/MAXFILE;dinode.addrs 扩一格 |
| `kernel/file.h` | inode.addrs 同步扩一格 |
| `kernel/fs.c` | `bmap` 加二级间接分支;`itrunc` 释放二级间接 |
| `kernel/stat.h` | 新增 `T_SYMLINK` |
| `kernel/fcntl.h` | 新增 `O_NOFOLLOW` |
| `kernel/sysfile.c` | 新增 `sys_symlink`;`sys_open` 跟随符号链接 |
| `kernel/syscall.h`/`syscall.c`/`user/usys.pl`/`user/user.h` | 注册 `symlink` 系统调用 |
| `Makefile` | fs 的 UPROGS 加 `_symlinktest` |
| `time.txt` | 耗时 |

---

## 4. 验证

```sh
make qemu
$ bigfile        # 应写入 65803 块并 "bigfile done; ok"
$ symlinktest    # test symlinks / concurrent symlinks 应 ok
$ usertests      # 应 ALL TESTS PASSED
# 退出:Ctrl-A X

python3 ./grade-lab-fs   # bigfile+usertests 较慢,约 3-4 分钟
```

**本次实测:**

```
== Test running bigfile == OK (78.3s)   wrote 65803 blocks
== Test symlinktest: symlinks == OK
== Test symlinktest: concurrent symlinks == OK
== Test usertests == OK (123.6s)
Score: 100/100
```

---

## 附:学习增强

### 前置知识(动手前先弄懂)
- inode(`dinode`/`inode`)与 `addrs[]`:直接块 vs 一级/二级间接块。
- `bmap`(文件块号→磁盘块号)、`readi`/`writei`、`namei`(路径→inode)。
- 写磁盘要包在 `begin_op()`…`end_op()`(日志)里。
- (通用材料见 master 分支 `reports/术语与概念速查表.md` 第 5 节。)

### 常见报错与排查
| 现象 | 原因 | 排查 |
|------|------|------|
| `bigfile` 写不到 65803 块 | 二级间接的两跳算错,或 MAXFILE 没更新 | 核对 `bn/NINDIRECT`(选一级块)、`bn%NINDIRECT`(块内下标) |
| `panic: bmap: out of range` | 范围判断漏了二级间接段 | 依次判 直接 / 一级(减 NDIRECT)/ 二级(减 NINDIRECT) |
| 删大文件后块泄漏 | `itrunc` 没释放二级间接的两层 | itrunc 里对称遍历两层全部 bfree |
| `exec symlinktest failed` | 测试程序没编进文件系统 | Makefile 的 fs UPROGS 加 `_symlinktest` |
| 打开符号链接死循环 | 跟随没有深度上限 | 跟随循环加深度上限(如 10)检测环 |

### 易错点自查清单
- [ ] `addrs[]` 数组要**扩一格**(`NDIRECT+2`),fs.h 与 file.h 同步改。
- [ ] `bmap` 二级间接是**两跳**;每层缺失就 balloc 并 log_write。
- [ ] `itrunc` 释放二级间接的**两层**都要遍历。
- [ ] `symlink` 用 `create(path, T_SYMLINK,...)` + `writei` 存目标路径。
- [ ] `open` 跟随符号链接要判 `O_NOFOLLOW`,并有**深度上限**防环。
- [ ] Makefile 记得加 `_symlinktest`。
