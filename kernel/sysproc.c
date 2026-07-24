#include "types.h"
#include "riscv.h"
#include "defs.h"
#include "date.h"
#include "param.h"
#include "memlayout.h"
#include "spinlock.h"
#include "proc.h"
#include "sysinfo.h"   // [6.S081 LAB syscall] struct sysinfo 的定义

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

// [6.S081 LAB syscall · sysinfo]
// sysinfo(info):收集系统信息填进内核局部变量 info,再整块拷贝到用户空间。
// 学习重点:内核不能直接写用户给的指针(那是用户虚拟地址,页表不同),
// 必须用 copyout 通过进程页表安全地写过去——这是内核/用户内存隔离的核心。
uint64
sys_sysinfo(void)
{
  uint64 addr;              // 用户传进来的 struct sysinfo* (用户虚拟地址)
  struct sysinfo info;
  struct proc *p = myproc();

  if(argaddr(0, &addr) < 0) // 取第 0 个参数:那个用户指针
    return -1;

  info.freemem = freemem(); // 空闲内存字节数(kalloc.c)
  info.nproc = procnum();   // 在用进程数(proc.c)

  // 把内核里填好的 info 拷到用户地址 addr。地址非法时 copyout 返回 -1,
  // 正好满足测试 testcall() 里"传坏指针要失败"的要求。
  if(copyout(p->pagetable, addr, (char *)&info, sizeof(info)) < 0)
    return -1;
  return 0;
}

// [6.S081 LAB syscall · trace]
// trace(mask):把用户传入的掩码存进当前进程,后续这个进程(及其 fork 出的子进程)
// 每次系统调用返回时,若掩码对应位为 1,就由 syscall() 打印一行跟踪信息。
uint64
sys_trace(void)
{
  int mask;
  if(argint(0, &mask) < 0)   // 取第 0 个参数(用户调用 trace(mask) 时的 mask)
    return -1;
  myproc()->trace_mask = mask;
  return 0;
}

// return how many clock tick interrupts have occurred
// since start.
uint64
sys_uptime(void)
{
  uint xticks;

  acquire(&tickslock);
  xticks = ticks;
  release(&tickslock);
  return xticks;
}
