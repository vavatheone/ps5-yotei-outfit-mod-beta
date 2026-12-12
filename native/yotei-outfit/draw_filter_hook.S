/* Tail forwarding preserves all six integer arguments, XMM arguments and the
 * original stack. Only RCX entries6..58 in the selected donor range are dropped.
 * R10/R11 are SysV caller-saved scratch, never arguments to this native helper. */
.section .entry,"ax",@progbits
.global draw_filter_emit
.type draw_filter_emit,@function
draw_filter_emit:
    movabs $0x1122334455667788, %r11
    lock incq 16(%r11)
    movq %rcx, %r10
    subq 8(%r11), %r10
    cmpq $192, %r10
    jb .Lforward
    cmpq $1888, %r10
    jae .Lforward
    testb $31, %r10b
    jne .Lforward
    lock incq 24(%r11)
    ret
.Lforward:
    jmpq *(%r11)
.size draw_filter_emit,.-draw_filter_emit
.section .note.GNU-stack,"",@progbits
