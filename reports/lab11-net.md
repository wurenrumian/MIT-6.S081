# Lab 11: Networking(net 分支)——学习报告

> 最后一个 lab:为 **E1000 网卡驱动**补上收发两个函数,让 xv6 能收发网络包(UDP、DNS)。核心是理解网卡与内核之间的 **DMA 描述符环(ring)**:双方通过一圈描述符 + 头尾指针协作,谁处理到哪、谁该处理下一个。
>
> 评分:`python3 ./grade-lab-net` → **Score: 100/100**(见文末)。

---

## 0. 心智模型:描述符环(ring)

网卡和内核不直接传数据,而是共用两圈"描述符":

```
发送环 TX ring:内核把要发的包填进描述符 → 推进 TDT(尾指针)→ 网卡取走发出去
接收环 RX ring:网卡把收到的包写进描述符、置 DD 位 → 内核从 RDT 之后取出处理
```

每个描述符记录一个包的**内存地址 + 长度 + 状态位**。关键状态位是 **DD(Descriptor Done)**:
- 发送:网卡发完一个描述符后置 DD → 内核据此知道这个槽位可回收;
- 接收:网卡收到包写好后置 DD → 内核据此知道这个槽位有新包。

内核只需操作两个寄存器:`E1000_TDT`(发送尾)、`E1000_RDT`(接收尾)。

---

## 1. 建议阅读顺序(★ 重点)

1. **`kernel/e1000.c` 的 `e1000_init`**(已给)：先看它怎么建 tx_ring / rx_ring、怎么给接收环预分配 mbuf。理解环的初始状态。
2. **`e1000_transmit`**：发送一个包的完整流程(查 DD → 回收旧 mbuf → 填描述符 → 推 TDT)。
3. **`e1000_recv`**：`e1000_intr` 收到中断后调用它,循环取出所有已到达的包。
4. `kernel/net.h` 的 mbuf 接口(mbufalloc/mbuffree/mbufput)——包在内核里就是一个 mbuf。

---

## 2. 逐题讲解

### 2.1 e1000_transmit(发送)

被网络栈调用来发一个以太网帧(mbuf):
1. **加锁**(多进程可能同时发包,要保护发送环)。
2. 读 `E1000_TDT` 得到软件下一个要用的槽位 `tail`。
3. **查 DD**:若 `tx_ring[tail]` 的 DD 位没置,说明上一次发送还没完成 → 环满 → 返回 -1(发送失败)。
4. 若该槽位挂着上一个 mbuf,`mbuffree` 释放它(网卡早发完了)。
5. 填描述符:`addr = m->head`、`length = m->len`、`cmd = EOP | RS`(整帧结束 + 发完置 DD 供回收);把 mbuf 存进 `tx_mbufs[tail]` 以便发完后释放。
6. `E1000_TDT = (tail+1) % TX_RING_SIZE` 推进尾指针,通知网卡有新包。

### 2.2 e1000_recv(接收)

由中断处理 `e1000_intr` 调用,循环处理所有已到达的包:
1. 待收槽位 = `(E1000_RDT + 1) % RX_RING_SIZE`(RDT 指向上一个已处理的)。
2. **查 DD**:若该描述符 DD 位没置,说明没有新包了,退出循环。
3. 取出 `rx_mbufs[tail]`,`mbufput` 设好长度,`net_rx(m)` 交给协议栈(它负责最终释放该 mbuf)。
4. **换新 mbuf**:给该槽位 `mbufalloc` 一个新的空 mbuf,`desc->addr` 指向它,`desc->status = 0` 清 DD 供网卡复用。
5. `E1000_RDT = tail` 推进尾指针。

**几个关键点**:
- 发送要**加锁**,接收在中断上下文循环处理直到没有新包。
- 发送前先靠 DD 位回收旧 mbuf,避免内存泄漏;接收后必须补一个新 mbuf,否则该槽位再也收不到包。
- 命令位 `RS` 让网卡发完置 DD,这是回收机制的前提。

---

## 3. 留痕索引

`grep -n "LAB net" kernel/e1000.c` 可看改动。本 lab 只改一个文件。

| 文件 | 改了什么 |
|------|----------|
| `kernel/e1000.c` | 实现 `e1000_transmit`(发送)与 `e1000_recv`(接收) |
| `Makefile` / `time.txt` | 工具链兼容 / 耗时 |

> `kernel/net.c`、`sysnet.c`、`pci.c`、`e1000_dev.h`、`user/nettests.c` 都是课程自带脚手架,未改。

---

## 4. 验证

net 测试需要在宿主机跑一个 UDP 回显服务器(评分脚本会自动 `make server` 起它),并靠 QEMU 的端口转发把包送进/送出 xv6。

```sh
# 一个终端:make server
# 另一个终端:make qemu,然后 $ nettests
python3 ./grade-lab-net   # 会自动起 server
```

**本次实测:**

```
== Test nettest: ping == OK
== Test nettest: single process == OK
== Test nettest: multi-process == OK
== Test nettest: DNS == OK
Score: 100/100
```
