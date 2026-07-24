// ┌─ [6.S081 LAB util · xargs] ─────────────────────────────────────────────
// │ 题目:实现简化版 xargs。它把"标准输入的每一行"当作额外参数,追加到给定命令后面执行。
// │   例:  find . b | xargs grep hello
// │     find 输出若干行(./b、./a/b ...),xargs 对每一行执行:grep hello <这一行>。
// │
// │ 学习目标:把前面学的东西串起来——
// │   1) 从标准输入 read 数据,按"行"切分;
// │   2) 用 fork() + exec() 执行外部程序(这正是 shell 跑命令的核心机制!);
// │   3) 理解 exec 的参数形式:char *argv[],以 0(NULL)结尾。
// │
// │ 关键心智模型:xargs 自己不"实现"grep,它只是"组装好参数再调用 grep 程序"。
// │   组装规则:新命令 = [原命令和它自带的参数...] + [从 stdin 读到的这一行]。
// │
// │ 建议阅读顺序:
// │   ① 先看 main 怎么把 argv[1..] 原样搬进新参数表 newargv;
// │   ② 看 read 循环怎么一个字符一个字符攒出一行(遇到 '\n' 就算一行读完);
// │   ③ 看 run():每读满一行,就 fork 一个子进程 exec 目标命令,父进程 wait;
// │   ④ 注意 exec 的 argv 数组最后一定要放一个 0 收尾。
// │
// │ 关键坑:
// │   - exec 成功后不会返回;返回了就说明失败,要报错并 exit;
// │   - 参数表结尾必须是 0,否则内核不知道参数到哪结束。
// └─────────────────────────────────────────────────────────────────────────

#include "kernel/types.h"
#include "kernel/stat.h"
#include "user/user.h"
#include "kernel/param.h"  // 提供 MAXARG:一条命令最多多少个参数

// run(): fork 一个子进程执行 argv 指定的命令,父进程等它结束。
// 学习:这三步(fork→子进程 exec→父进程 wait)就是 shell 运行任何命令的骨架。
void
run(char **argv)
{
  if(fork() == 0){
    exec(argv[0], argv);            // 用新程序替换掉当前子进程的内存镜像
    fprintf(2, "xargs: exec %s failed\n", argv[0]);  // 走到这说明 exec 失败了
    exit(1);
  }
  wait(0);                          // 父进程等子进程执行完,再处理下一行
}

int
main(int argc, char *argv[])
{
  char *newargv[MAXARG];  // 组装好的新参数表
  int newargc = 0;

  // ① 先把 xargs 后面跟的"原命令 + 它自带的参数"原样搬过来。
  //    执行 `xargs grep hello` 时:argv[1]="grep", argv[2]="hello",都要保留。
  for(int i = 1; i < argc; i++)
    newargv[newargc++] = argv[i];

  int base = newargc;     // 记住"固定参数"有几个,每处理完一行要退回到这里

  char buf[512];          // 攒当前这一行的字符
  int n = 0;              // buf 里已经有多少字符
  char c;

  // ② 从标准输入(fd 0)一个字符一个字符地读。read 返回 1 表示读到 1 个字符;返回 0 表示 EOF。
  while(read(0, &c, 1) == 1){
    if(c == '\n'){
      // 一行读完:把这一行作为一个额外参数追加,然后执行命令。
      buf[n] = 0;                       // 给这一行补上字符串结束符
      newargv[newargc++] = buf;         // 追加为最后一个参数
      newargv[newargc] = 0;             // 学习:exec 的参数表必须以 0 结尾
      run(newargv);
      // 复位,准备读下一行:参数个数退回固定部分,行缓冲清零。
      newargc = base;
      n = 0;
    } else {
      buf[n++] = c;
    }
  }
  exit(0);
}
