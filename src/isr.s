/* Interrupt entry stubs (64-bit): save all registers, call the C handler with a pointer to them, restore, iretq. */
.code64
.extern isr_handler
.macro ISR_NOERR n
.global isr\n
isr\n:
    push $0
    push $\n
    jmp isr_common
.endm
.macro ISR_ERR n
.global isr\n
isr\n:
    push $\n
    jmp isr_common
.endm

ISR_NOERR 0
ISR_NOERR 1
ISR_NOERR 2
ISR_NOERR 3
ISR_NOERR 4
ISR_NOERR 5
ISR_NOERR 6
ISR_NOERR 7
ISR_ERR   8
ISR_NOERR 9
ISR_ERR   10
ISR_ERR   11
ISR_ERR   12
ISR_ERR   13
ISR_ERR   14
ISR_NOERR 15
ISR_NOERR 16
ISR_ERR   17
ISR_NOERR 18
ISR_NOERR 19
/* hardware interrupts (after remapping the PIC): 32 = timer, 33 = keyboard */
ISR_NOERR 32
ISR_NOERR 33
ISR_NOERR 34
ISR_NOERR 35
ISR_NOERR 36
ISR_NOERR 37
ISR_NOERR 38
ISR_NOERR 39
ISR_NOERR 40
ISR_NOERR 41
ISR_NOERR 42
ISR_NOERR 43
ISR_NOERR 44
ISR_NOERR 45
ISR_NOERR 46
ISR_NOERR 47
/* system calls from 32-bit user programs (Linux and Windows): int 0x80 */
ISR_NOERR 128
/* the desktop yields the CPU to programs: int 0x81 (kernel only) */
ISR_NOERR 129

isr_common:
    push %rax
    push %rbx
    push %rcx
    push %rdx
    push %rsi
    push %rdi
    push %rbp
    push %r8
    push %r9
    push %r10
    push %r11
    push %r12
    push %r13
    push %r14
    push %r15
    mov %rsp, %rdi            /* struct regs * */
    cld
    call isr_handler
    mov %rax, %rsp            /* resume this frame: same task, or the next one */
    pop %r15
    pop %r14
    pop %r13
    pop %r12
    pop %r11
    pop %r10
    pop %r9
    pop %r8
    pop %rbp
    pop %rdi
    pop %rsi
    pop %rdx
    pop %rcx
    pop %rbx
    pop %rax
    add $16, %rsp             /* drop interrupt number + error code */
    iretq

.global gdt_flush
gdt_flush:
    lgdt (%rdi)
    mov $0x10, %ax
    mov %ax, %ds
    mov %ax, %es
    mov %ax, %fs
    mov %ax, %gs
    mov %ax, %ss
    pushq $0x08               /* reload CS with a far return */
    lea 1f(%rip), %rax
    push %rax
    lretq
1:  ret

.global idt_load
idt_load:
    lidt (%rdi)
    ret

/* user mode: user_run(entry, user_stack) enters a 32-bit program in ring 3 (compatibility mode);
   user_return(code) (called from a system call or fault handler) comes back here */
.global user_run
.global user_return
.global tss_flush
.extern user_saved_rsp
.extern user_fs
user_run:
    mov %edi, %edi            /* entry and stack are 32-bit values: clear the upper halves */
    mov %esi, %esi
    push %rbp
    push %rbx
    push %r12
    push %r13
    push %r14
    push %r15
    mov %rsp, user_saved_rsp(%rip)
    mov $0x23, %ax            /* user data segment (RPL 3) */
    mov %ax, %ds
    mov %ax, %es
    mov %ax, %gs
    movw user_fs(%rip), %ax   /* FS: 0x3B = Windows thread block (TEB) for .exe programs */
    mov %ax, %fs
    pushq $0x23               /* ss */
    push %rsi                 /* rsp */
    pushfq
    pop %rax
    or $0x200, %rax           /* interrupts on in user mode */
    push %rax                 /* rflags */
    pushq $0x1B               /* cs: 32-bit user code (RPL 3) */
    push %rdi                 /* rip */
    xor %eax, %eax
    xor %ebx, %ebx
    xor %ecx, %ecx
    xor %edx, %edx
    xor %esi, %esi
    xor %edi, %edi
    xor %ebp, %ebp
    xor %r8d, %r8d
    xor %r9d, %r9d
    xor %r10d, %r10d
    xor %r11d, %r11d
    iretq
user_return:
    mov %edi, %eax            /* exit code */
    mov user_saved_rsp(%rip), %rsp
    mov $0x10, %cx
    mov %cx, %ds
    mov %cx, %es
    mov %cx, %fs
    mov %cx, %gs
    mov %cx, %ss
    pop %r15
    pop %r14
    pop %r13
    pop %r12
    pop %rbx
    pop %rbp
    sti
    ret
tss_flush:
    mov $0x28, %ax
    ltr %ax
    ret
