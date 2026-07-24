#include "types.h"
#include "riscv.h"
#include "defs.h"
#include "date.h"
#include "param.h"
#include "memlayout.h"
#include "spinlock.h"
#include "proc.h"

uint64
sys_exit(void)
{
  int n;
  if(argint(0, &n) < 0)
    return -1;
  exit(n);
  return 0;  // not reached
}

uint64
sys_getpid(void)
{
  return myproc()->pid;
}

uint64
sys_fork(void)
{
  return fork();
}

uint64
sys_wait(void)
{
  uint64 p;
  if(argaddr(0, &p) < 0)
    return -1;
  return wait(p);
}

uint64
sys_sbrk(void)
{
  int addr;
  int n;

  if(argint(0, &n) < 0)
    return -1;
  addr = myproc()->sz;
  if(growproc(n) < 0)
    return -1;
  return addr;
}

uint64
sys_sleep(void)
{
  int n;
  uint ticks0;

  if(argint(0, &n) < 0)
    return -1;
  backtrace();  // [6.S081 LAB traps · backtrace] bttest 调用 sleep(1) 时,借此打印调用栈
  acquire(&tickslock);
  ticks0 = ticks;
  while(ticks - ticks0 < n){
    if(myproc()->killed){
      release(&tickslock);
      return -1;
    }
    sleep(&ticks, &tickslock);
  }
  release(&tickslock);
  return 0;
}

uint64
sys_kill(void)
{
  int pid;

  if(argint(0, &pid) < 0)
    return -1;
  return kill(pid);
}

// return how many clock tick interrupts have occurred
// since start.
// [6.S081 LAB traps · alarm]
// sigalarm(interval, handler):登记一个周期性报警。此后每过 interval 个时钟
// 中断,内核就让本进程"顺路"去执行一次用户函数 handler。interval=0 关闭报警。
uint64
sys_sigalarm(void)
{
  int interval;
  uint64 handler;
  if(argint(0, &interval) < 0 || argaddr(1, &handler) < 0)
    return -1;

  struct proc *p = myproc();
  p->alarm_interval = interval;
  p->alarm_handler = handler;
  p->alarm_ticks = 0;   // 重新计时
  return 0;
}

// sigreturn():用户处理函数结束时调用。把进入 handler 前保存的寄存器全部还原,
// 让程序回到"当初被定时中断打断的那条指令",就像什么都没发生过。
uint64
sys_sigreturn(void)
{
  struct proc *p = myproc();
  *p->trapframe = p->alarm_tf;  // 还原现场(含 epc、所有通用寄存器)
  p->alarm_running = 0;         // 报警处理结束,允许下一次触发

  // 学习:注意这里返回的是"还原后的 a0"。因为外层 syscall() 会用本函数的返回值
  // 覆盖 trapframe->a0,若返回别的值就会破坏被中断程序的 a0 寄存器。
  return p->trapframe->a0;
}

uint64
sys_uptime(void)
{
  uint xticks;

  acquire(&tickslock);
  xticks = ticks;
  release(&tickslock);
  return xticks;
}
