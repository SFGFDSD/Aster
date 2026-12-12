bits 64
default rel
section .start
extern kmain, bss_start, bss_end
global entry
entry:
    xor eax,eax
    mov edi,0
    lea rdi,[bss_start]
    lea rcx,[bss_end]
    sub rcx,rdi
    rep stosb
    lea rsp,[kstack0]
    xor ebp,ebp
    call kmain
    ud2
section .bss
alignb 16
    resb 65536
kstack0:
user_sp: resq 1
global top
top: resq 1
section .text
global gdt_set, syscall_gate, context_switch, user_return
extern handle, first_run
gdt_set:
    lgdt [rdi]
    push qword 8
    lea rax,[.reload]
    push rax
    retfq
.reload:
    mov eax,16
    mov ds,ax
    mov es,ax
    mov ss,ax
    xor eax,eax
    mov fs,ax
    mov gs,ax
    mov eax,40
    ltr ax
    ret
; non-preemptible kernel: all context switches are at explicit yield points.
context_switch:
    push rbp
    push rbx
    push r12
    push r13
    push r14
    push r15
    mov [rdi],rsp
    mov rsp,rsi
    pop r15
    pop r14
    pop r13
    pop r12
    pop rbx
    pop rbp
    ret
global first_frame
first_frame:
    mov rdi,rsp
    call first_run
    jmp user_return
syscall_gate:
    mov [user_sp],rsp
    mov rsp,[top]
    push qword 27
    push qword [user_sp]
    push r11
    push qword 35
    push rcx
    push qword 0
    push qword 128
    jmp trap_entry
%assign i 0
%rep 48
isr%+i:
%if i!=8 && i!=10 && i!=11 && i!=12 && i!=13 && i!=14 && i!=17 && i!=21 && i!=29 && i!=30
    push qword 0
%endif
    push qword i
    jmp trap_entry
%assign i i+1
%endrep
trap_entry:
    cld
    push rax
    push rcx
    push rdx
    push rbx
    push rbp
    push rsi
    push rdi
    push r8
    push r9
    push r10
    push r11
    push r12
    push r13
    push r14
    push r15
    mov rdi,rsp
    mov rbp,rsp
    and rsp,-16
    call handle
    mov rsp,rbp
user_return:
    pop r15
    pop r14
    pop r13
    pop r12
    pop r11
    pop r10
    pop r9
    pop r8
    pop rdi
    pop rsi
    pop rbp
    pop rbx
    pop rdx
    pop rcx
    pop rax
    add rsp,16
    iretq
section .rodata
global vectors
vectors:
%assign i 0
%rep 48
    dq isr%+i
%assign i i+1
%endrep
section .note.GNU-stack noalloc noexec nowrite progbits
