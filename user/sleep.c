// ┌─ [6.S081 LAB util · sleep] ─────────────────────────────────────────────
// │ 题目:实现 UNIX 的 sleep,让 shell 里可以执行 `sleep 10`,暂停 10 个 tick。
// │ 学习目标:第一次写一个"用户程序",搞懂三件事——
// │   1) 用户程序的入口是 main(int argc, char *argv[]),命令行参数怎么拿;
// │   2) sleep 是一个"系统调用"(syscall):用户态请内核帮忙做事;
// │   3) 程序结束一定要 exit(),不能 return(xv6 里没有 C 运行时帮你收尾)。
// │
// │ 建议阅读顺序(新手照这个走):
// │   ① 先看下面 3 个 #include,知道每个头文件给了你什么(见注释);
// │   ② 看 main 怎么用 argc 判断"用户到底给没给参数";
// │   ③ 看 atoi 把字符串 "10" 变成数字 10;
// │   ④ 看 sleep(n) 这一句——它声明在 user/user.h,真正实现在内核
// │      kernel/sysproc.c 的 sys_sleep()。想深入的话跳过去读一眼。
// └─────────────────────────────────────────────────────────────────────────

#include "kernel/types.h"  // 定义 xv6 的基础类型别名,如 uint、uint64。几乎每个用户程序都要它。
#include "kernel/stat.h"   // 定义 struct stat / 文件类型常量。sleep 用不到,但按惯例带上。
#include "user/user.h"     // 用户态能调用的所有函数清单:sleep()、exit()、fprintf()、atoi() 都在这里声明。

int
main(int argc, char *argv[])
{
  // argc = 参数个数(含程序名本身)。执行 `sleep 10` 时:
  //   argc == 2, argv[0] == "sleep", argv[1] == "10"。
  // 学习:所以"用户有没有给睡眠时间"就等价于判断 argc 是不是 2。
  if(argc != 2){
    // fprintf(2, ...) 里的 2 是文件描述符 2 = 标准错误(stderr)。
    // 学习:错误信息要写 stderr(2),正常输出才写 stdout(1),这是 UNIX 惯例。
    fprintf(2, "usage: sleep <ticks>\n");
    exit(1);  // 非 0 退出码表示"出错了"。
  }

  // 学习:命令行参数永远是"字符串"。argv[1] 是 "10" 这个字符串,
  //       必须用 atoi(ascii to integer)把它翻译成整数 10 才能当次数用。
  int ticks = atoi(argv[1]);

  // 学习:这就是本题的主角——一次系统调用。
  //   sleep 声明在 user/user.h:24;调用它会陷入内核,
  //   内核 kernel/sysproc.c 的 sys_sleep() 把当前进程挂起 ticks 个时钟中断。
  sleep(ticks);

  // 学习:xv6 用户程序必须用 exit() 结束,不能写 `return 0;`。
  //   因为 main 是被一小段汇编(user/usys.S 之前的引导)调用的,
  //   return 之后没有 C 运行时接管,会跑飞。exit(0) 表示"正常结束"。
  exit(0);
}
