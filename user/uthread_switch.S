	.text

	/*
         * [6.S081 LAB thread · uthread]
         * void thread_switch(uint64 old, uint64 new);
         * 保存"当前线程"的被调用者保存寄存器到 old 指向的上下文,
         * 再从 new 指向的上下文恢复"目标线程"的寄存器,然后 ret。
         *
         * 为什么只存这 14 个寄存器?RISC-V 调用约定里,ra/sp/s0~s11 是"被调用者保存"的,
         * 其余(a0~a7、t0~t6)由调用方负责——thread_switch 是被普通 C 函数调用的,
         * 编译器已经在调用点替我们保存好了那些临时寄存器,所以这里只管这 14 个。
         * ret 会跳到恢复出来的 ra:对新建线程来说,那就是它的入口函数。
         */

	.globl thread_switch
thread_switch:
	sd ra, 0(a0)
	sd sp, 8(a0)
	sd s0, 16(a0)
	sd s1, 24(a0)
	sd s2, 32(a0)
	sd s3, 40(a0)
	sd s4, 48(a0)
	sd s5, 56(a0)
	sd s6, 64(a0)
	sd s7, 72(a0)
	sd s8, 80(a0)
	sd s9, 88(a0)
	sd s10, 96(a0)
	sd s11, 104(a0)

	ld ra, 0(a1)
	ld sp, 8(a1)
	ld s0, 16(a1)
	ld s1, 24(a1)
	ld s2, 32(a1)
	ld s3, 40(a1)
	ld s4, 48(a1)
	ld s5, 56(a1)
	ld s6, 64(a1)
	ld s7, 72(a1)
	ld s8, 80(a1)
	ld s9, 88(a1)
	ld s10, 96(a1)
	ld s11, 104(a1)

	ret    /* return to ra */
