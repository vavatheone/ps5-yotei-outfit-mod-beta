/* c42bef ->c53d80(output,manager,binding), with XMM camera inputs untouched.
 * Capture actual native4x4 output for any of the six owned mesh records.
 * Each sample occupies TWO consecutive48-byte trace rows: mesh/binding at0/8,
 * four header dequant floats at16,64 matrix bytes at32. No GPU data changed. */
.section .entry,"ax",@progbits
.global transform_trace
.type transform_trace,@function
transform_trace:
    push %rbx
    push %r12
    push %r13
    movabs $0x1122334455667788,%rbx
    lock incl 36(%rbx)
    mov %rdi,%r12
    mov %rdx,%r13
    call *8(%rbx)
    mov %rax,%r10
    lock incl 40(%rbx)
    mov (%r13),%r8
    mov %r8,%rax
    sub 24(%rbx),%rax
    cmp $3072,%rax
    jae .Ldone
    test $511,%eax
    jne .Ldone
    lock incl 48(%rbx)
    mov $2,%eax
    lock xadd %eax,52(%rbx)
    cmp $62,%eax
    ja .Ldone
    lea (%rax,%rax,2),%rax
    shl $4,%rax
    lea 56(%rbx,%rax),%rdx
    mov %r8,(%rdx)
    mov %r13,8(%rdx)
    mov 0x38(%r8),%rax
    mov %rax,16(%rdx)
    mov 0x40(%r8),%rax
    mov %rax,24(%rdx)
    lea 32(%rdx),%rdi
    mov %r12,%rsi
    mov $8,%ecx
    rep movsq
.Ldone:
    lock decl 36(%rbx)
    mov %r10,%rax
    pop %r13
    pop %r12
    pop %rbx
    ret
.size transform_trace,.-transform_trace
.section .note.GNU-stack,"",@progbits
