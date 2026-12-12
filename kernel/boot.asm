; Aster / BIOS IDE disk, stage 1 and 2. No GRUB or OS-specific loader.
org 0x7c00
bits 16
jmp 0:start
start:
    cli
    xor ax,ax
    mov ds,ax
    mov es,ax
    mov ss,ax
    mov sp,0x7c00
    sti
    cld
    mov [drive],dl
    call read
    jmp stage2
read:
    mov dl,[drive]
    mov si,dap
    mov ah,0x42
    int 0x13
    jc failed
    ret
failed:
    mov si,err
.next: lodsb
    test al,al
    jz .end
    mov ah,14
    mov bx,7
    int 0x10
    jmp .next
.end: cli
    hlt
    jmp .end
err db 'Aster: check BIOS, VBE and IDE boot disk',0
drive db 0
align 4
dap: db 16,0
    dw 7,0x7e00,0
    dq 1
times 446-($-$$) db 0
    db 0x80,0,1,0,0x7f,0xfe,0xff,0xff
    dd 2048, DISK_SECTORS-2048
times 510-($-$$) db 0
dw 0xaa55
stage2:
    mov word [dap+4],0
    mov word [dap+6],0x1000
    mov dword [dap+8],8
.load:
    mov word [dap+2],64
    call read
    add word [dap+6],2048
    add dword [dap+8],64
    cmp dword [dap+8], 8+KERNEL_BLOCKS*64
    jb .load
    mov dword [0x9200], 0 ; do not invent memory beyond the E820 map
    xor ebx,ebx
.mem:
    mov di,0x9400
    mov eax,0xe820
    mov ecx,20
    mov edx,'PAMS'
    int 0x15
    jc .memend
    cmp dword [di+16],1
    jne .more
    cmp dword [di+4],0
    jne .more
    mov eax,[di]
    cmp eax,0x100000
    ja .more
    add eax,[di+8]
    cmp eax,[0x9200]
    jbe .more
    mov [0x9200],eax
.more: test ebx,ebx
    jnz .mem
.memend:
    mov di,0x9400
    mov dword [di],'VBE2'
    mov ax,0x4f00
    int 0x10
    cmp ax,0x4f
    jne failed
    mov bp,sizes
.nextsize:
    cmp word [bp],0
    je failed
    mov si,[0x940e]
    mov fs,[0x9410]
.mode:
    mov cx,[fs:si]
    add si,2
    cmp cx,0xffff
    jne .query
    add bp,4
    jmp .nextsize
.query:
    mov di,0x9000
    mov ax,0x4f01
    pusha
    int 0x10
    popa
    test word [di],0x80
    jz .mode
    cmp byte [di+25],32
    jne .mode
    mov eax,[di+18]
    cmp eax,[bp]
    jne .mode
    mov bx,cx
    or bx,0x4000
    mov ax,0x4f02
    int 0x10
    cmp ax,0x4f
    jne failed
    cli
    in al,0x92
    or al,2
    out 0x92,al
    lgdt [gdtptr]
    mov eax,cr0
    or eax,1
    mov cr0,eax
    jmp 8:protected
sizes: dw 1280,800,1280,768,1280,720,1024,768,800,600,0
align 8
gdt: dq 0,0x00cf9a000000ffff,0x00cf92000000ffff,0x00af9a000000ffff
gdtptr: dw 31
    dd gdt
bits 32
protected:
    mov ax,16
    mov ds,ax
    mov es,ax
    mov ss,ax
    mov fs,ax
    mov gs,ax
    cld
    mov esi,0x10000
    mov edi,0x200000
    mov ecx,KERNEL_BLOCKS*8192
    rep movsd
    mov edi,0x1000
    mov ecx,6144
    xor eax,eax
    rep stosd
    mov dword [0x1000],0x2003
    mov dword [0x1800],0x2003
    mov dword [0x1ff8],0x2003
    mov dword [0x2ff0],0x3003
    mov dword [0x2ff8],0x4003
    mov dword [0x2000],0x3003
    mov dword [0x2008],0x4003
    mov dword [0x2010],0x5003
    mov dword [0x2018],0x6003
    mov edi,0x3000
    mov eax,0x83
    mov ecx,2048
.pde:
    mov [edi],eax
    add edi,8
    add eax,0x200000
    loop .pde
    mov eax,cr4
    or eax,0x620
    mov cr4,eax
    mov eax,0x1000
    mov cr3,eax
    mov ecx,0xc0000080
    rdmsr
    or eax,0x901
    wrmsr
    mov eax,cr0
    and eax,0xfffffff3
    or eax,0x80010002
    mov cr0,eax
    jmp 24:long_mode
bits 64
long_mode:
    mov rax,0xffffffff80200000
    jmp rax
times 4096-($-$$) db 0
