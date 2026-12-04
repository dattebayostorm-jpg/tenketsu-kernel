/* Interrupt entry stubs: save registers, call the C handler with the interrupt number, restore, return. */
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

isr_common:
    pusha
    push %esp                 /* pointer to the saved registers */
    call isr_handler
    add $4, %esp
    popa
    add $8, %esp              /* drop interrupt number + error code */
    iret

.global gdt_flush
gdt_flush:
    mov 4(%esp), %eax
    lgdt (%eax)
    mov $0x10, %ax
    mov %ax, %ds
    mov %ax, %es
    mov %ax, %fs
    mov %ax, %gs
    mov %ax, %ss
    ljmp $0x08, $1f
1:  ret

.global idt_load
idt_load:
    mov 4(%esp), %eax
    lidt (%eax)
    ret

/* Linux system calls: int 0x80 (callable from user mode) */
ISR_NOERR 128

/* user mode: user_run(entry, user_stack) jumps to ring 3; user_return(code) (from a system call) comes back here */
.global user_run
.global user_return
.global tss_flush
.extern user_saved_esp
.extern user_fs
user_run:
    push %ebp
    push %ebx
    push %esi
    push %edi
    mov %esp, user_saved_esp
    mov 20(%esp), %ecx        /* entry */
    mov 24(%esp), %edx        /* user stack */
    mov $0x23, %ax            /* user data segment (RPL 3) */
    mov %ax, %ds
    mov %ax, %es
    mov %ax, %fs
    mov %ax, %gs
    movw user_fs, %ax         /* FS: 0x33 = Windows thread block (TEB) for .exe programs */
    mov %ax, %fs
    push $0x23                /* ss */
    push %edx                 /* esp */
    pushf
    pop %eax
    or $0x200, %eax           /* interrupts on in user mode */
    push %eax                 /* eflags */
    push $0x1B                /* cs: user code (RPL 3) */
    push %ecx                 /* eip */
    xor %eax, %eax
    xor %ebx, %ebx
    xor %ecx, %ecx
    xor %edx, %edx
    xor %esi, %esi
    xor %edi, %edi
    xor %ebp, %ebp
    iret
user_return:
    mov 4(%esp), %eax         /* exit code */
    mov user_saved_esp, %esp
    mov $0x10, %cx
    mov %cx, %ds
    mov %cx, %es
    mov %cx, %fs
    mov %cx, %gs
    mov %cx, %ss
    pop %edi
    pop %esi
    pop %ebx
    pop %ebp
    sti
    ret
tss_flush:
    mov $0x28, %ax
    ltr %ax
    ret
