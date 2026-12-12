/*13db5e8 -> memcpy(destination,selected vertex SRDs,bytes). Rbx at this
 * callsite is the native stage state. Preserve arguments/return, record the
 * complete first16-byte position descriptor before/after the native copy.
 * draw_trace_state.source_shader is the expected private position address key.
 * Row: entry=destination, definition=source second qword, shader=source first,
 * key=destination first, effect=copy bytes, actor_index=active descriptor count,
 * context=destination second qword. */
.section .entry,"ax",@progbits
.global vertex_set_trace
.type vertex_set_trace,@function
vertex_set_trace:
    push %rbx
    push %r12
    push %r13
    push %r14
    push %r15
    mov %rbx,%r15
    movabs $0x1122334455667788,%rbx
    lock incl 36(%rbx)
    mov %rdi,%r12
    mov %rsi,%r13
    mov %rdx,%r14
    call *8(%rbx)
    mov %rax,%r10
    lock incl 40(%rbx)
    cmp $16,%r14
    jb .Ldone
    mov (%r13),%r9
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
    mov 8(%r13),%rax
    mov %rax,8(%rdx)
    mov %r9,16(%rdx)
    mov (%r12),%rax
    mov %rax,24(%rdx)
    mov %r14d,32(%rdx)
    mov 0x40(%r15),%eax
    mov %eax,36(%rdx)
    mov 8(%r12),%rax
    mov %rax,40(%rdx)
.Ldone:
    lock decl 36(%rbx)
    mov %r10,%rax
    pop %r15
    pop %r14
    pop %r13
    pop %r12
    pop %rbx
    ret
.size vertex_set_trace,.-vertex_set_trace
.section .note.GNU-stack,"",@progbits
