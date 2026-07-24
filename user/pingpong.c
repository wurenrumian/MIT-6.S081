// ┌─ [6.S081 LAB util · pingpong] ──────────────────────────────────────────
// │ 题目:父子进程用管道来回传一个字节:父 → 子("ping"),子 → 父("pong")。
// │   子进程收到后打印 "<pid>: received ping",父进程收到后打印 "<pid>: received pong"。
// │ 学习目标:第一次接触"进程"和"进程间通信(IPC)"——
// │   1) pipe() 造一根单向水管,一端写(fd[1])、一端读(fd[0]);
// │   2) fork() 把当前进程一分为二,父子共享打开的管道;
// │   3) 用两根管道实现双向通信,并用 read 阻塞来做"同步"。
// │
// │ 关键心智模型:管道是"单向"的。要双向,就得开两根:
// │      p2c(parent→child) 和 c2p(child→parent)。
// │   read() 在没数据时会"阻塞"(卡住等),这天然帮我们排好了先后顺序。
// │
// │ 建议阅读顺序:
// │   ① 先看两次 pipe() 建了两根管子;
// │   ② 看 fork() 之后代码怎么"分岔":child==0 是子进程,否则是父进程;
// │   ③ 顺着 ping→pong 的数据流读一遍,注意每一步 read/write 配对。
// └─────────────────────────────────────────────────────────────────────────

#include "kernel/types.h"
#include "kernel/stat.h"
#include "user/user.h"

int
main(int argc, char *argv[])
{
  // 学习:一根管道用一个含两个 fd 的数组表示。
  //   p2c[0] 读端、p2c[1] 写端。约定:数据从 [1] 写进去,从 [0] 读出来。
  int p2c[2];  // parent → child(父给子发 ping)
  int c2p[2];  // child  → parent(子给父发 pong)

  pipe(p2c);   // 学习:pipe() 是系统调用,成功后 p2c[0]/p2c[1] 变成两个可用 fd。
  pipe(c2p);

  char buf[1];  // 只传 1 个字节,题目只要求"传递一个字节"。

  int pid = fork();  // 学习:fork() 一次调用、返回两次!父进程里返回子的 pid;子进程里返回 0。

  if(pid == 0){
    // ===== 子进程 =====
    // 学习:子进程只用到 p2c 的读端 和 c2p 的写端,其余两端应尽早 close。
    //       不关多余的端,管道永远不会读到 EOF,可能导致卡死——这是常见坑。
    close(p2c[1]);
    close(c2p[0]);

    read(p2c[0], buf, 1);                       // 阻塞等父进程的 ping
    printf("%d: received ping\n", getpid());    // getpid() 拿到自己的进程号
    write(c2p[1], buf, 1);                       // 把这个字节回传给父(pong)

    close(p2c[0]);
    close(c2p[1]);
    exit(0);
  } else {
    // ===== 父进程 =====
    close(p2c[0]);
    close(c2p[1]);

    write(p2c[1], buf, 1);                       // 先发 ping 给子
    read(c2p[0], buf, 1);                        // 阻塞等子进程回的 pong
    printf("%d: received pong\n", getpid());

    close(p2c[1]);
    close(c2p[0]);

    wait(0);  // 学习:父进程用 wait 收尸,等子进程结束,避免留下僵尸进程。
    exit(0);
  }
}
