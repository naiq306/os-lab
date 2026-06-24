#include <asm/biosdef.h>
#include <csr.h>

// os size location (os_size could be sectors [p1-task3] or bytes [p1-task4])
.equ os_size_loc, 0x502001fc
// task number location (short)
.equ task_num_loc, 0x502001fa
// task info array offset location (uint64_t byte offset in image)
.equ task_info_addr_loc, 0x502001f2

// kernel address (move kernel to here, and jmp here to start kernel)
.equ kernel, 0x50202000

// BIOS function entry (jump here to use BIOS APIs)
.equ bios_func_entry, 0x50150000

.text
.global main

main:
	// fence on all memory and I/O
	fence
    // a0 is mhartid
	bnez a0, secondary

	// [p1-task1] call BIOS to print string "It's bootblock!"
	li  a7, BIOS_PUTSTR
	la	a0, msg
	jal bios_func_entry

	// TODO: [p1-task2] call BIOS to read kernel in SD card

	li	a7, BIOS_SDREAD
	la	a0, kernel
	la	s0, os_size_loc
	lh	a1, 0(s0)
	li	a2, 1
	jal bios_func_entry
	// a0: mem_address
	// a1: num_of_blocks
	// a2: block_id

	// TODO: [p1-task4] load task-related arguments and pass them to kernel
	la  s1, task_num_loc
	lh  a3, 0(s1)             // a3 <- tasknum
	la  s2, task_info_addr_loc
	ld  a4, 0(s2)             // a4 <- task_info_offset in image (bytes)


	// TODO: [p1-task2] jump to kernel to start UCAS-OS
	jal kernel

	/************************************************************/
secondary:
	/* TODO [P3-task3]: 
	 * 1. Mask all interrupts
	 * 2. let stvec pointer to kernel_main
	 * 3. enable software interrupt for ipi
	 */

	// 1. Mask all interrupts
	li  t0, SR_SIE
	csrc CSR_SSTATUS, t0

	// 2. Point STVEC to kernel entry (flat image at 0x50201000)
	la  t0, kernel
	csrw CSR_STVEC, t0

	// 3. Enable supervisor software interrupt (SSIP)
	li  t1, SIE_SSIE
	csrs CSR_SIE, t1
	// Also enable global SIE
	li  t2, SR_SIE
	csrs CSR_SSTATUS, t2

wait_for_wakeup:
	wfi
	j wait_for_wakeup

	/************************************************************/
// while(1) --> stop here
stop:
	j stop
	nop

.data

msg: .string "It's Zhiqian's bootloader...\n\r"

