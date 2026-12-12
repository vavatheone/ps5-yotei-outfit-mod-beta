/* Wrapper for13da98d ->1727010(stage,register,1,SRD). Forward the native
 * setter, preserve its return, and sample the selected private descriptor's
 * first64 bits before/after hardware register mapping. No GPU data is changed.
 * State layout is draw_trace_state; source_shader holds expected SRD word0/1.
 * Rows: entry=stage, definition=program, shader=input key, key=output key,
 * effect=register, actor_index=hardware dword offset, context=output address. */
.section .entry,"ax",@progbits
.global texture_set_trace
.type texture_set_trace,@function
texture_set_trace:
    push %rbx
    push %r12
    push %r13
    push %r14
    push %r15
    movabs $0x1122334455667788,%rbx
    lock incl 36(%rbx)
    mov %rdi,%r12
    mov %esi,%r13d
    mov %rcx,%r14
    call *8(%rbx)
    mov %rax,%r15
    lock incl 40(%rbx)
    mov (%r14),%r9
    cmp 24(%rbx),%r9
    jne .Ldone
    lock incl 48(%rbx)
    mov $1,%eax
    lock xadd %eax,52(%rbx)
    cmp $64,%eax
    jae .Ldone
    lea (%rax,%rax,2),%rax
    shl $4,%rax
    lea 56(%rbx,%rax),%rdx
    mov %r12,(%rdx)
    mov 8(%r12),%r8
    mov %r8,8(%rdx)
    mov %r9,16(%rdx)
    mov %r13d,32(%rdx)
    movl $-1,36(%rdx)
    movq $0,24(%rdx)
    movq $0,40(%rdx)
    movzwl 0x2e(%r8),%eax
    cmp %eax,%r13d
    jae .Ldone
    mov 8(%r8),%rax
    movzwl (%rax,%r13,2),%eax
    and $0x7fff,%eax
    mov %eax,36(%rdx)
    cmp $0x7fff,%eax
    je .Ldone
    cmp $32,%eax
    jae .Lspill
    mov 16(%r12),%rcx
    lea (%rcx,%rax,4),%rax
    jmp .Lread
.Lspill:
    mov 24(%r12),%rcx
    lea -128(%rcx,%rax,4),%rax
.Lread:
    mov %rax,40(%rdx)
    mov (%rax),%rax
    mov %rax,24(%rdx)
.Ldone:
    lock decl 36(%rbx)
    mov %r15,%rax
    pop %r15
    pop %r14
    pop %r13
    pop %r12
    pop %rbx
    ret
.size texture_set_trace,.-texture_set_trace
.section .note.GNU-stack,"",@progbits
