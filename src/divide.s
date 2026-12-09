.syntax unified
.cpu arm7tdmi
.arm
.text
.global __aeabi_uidivmod, __aeabi_uidiv, __aeabi_idivmod, __aeabi_idiv
.type __aeabi_uidiv, %function
.type __aeabi_uidivmod, %function
.type __aeabi_idiv, %function
.type __aeabi_idivmod, %function
__aeabi_uidiv:
__aeabi_uidivmod:
    mov r2, #0
    mov r3, #1
    cmp r1, #0
    beq 3f
1:  cmp r1, r0
    bhs 2f
    tst r1, #0x80000000
    bne 2f
    mov r1, r1, lsl #1
    mov r3, r3, lsl #1
    b 1b
2:  cmp r0, r1
    subhs r0, r0, r1
    orrhs r2, r2, r3
    mov r1, r1, lsr #1
    movs r3, r3, lsr #1
    bne 2b
3:  mov r1, r0
    mov r0, r2
    bx lr
__aeabi_idiv:
__aeabi_idivmod:
    swi 0x60000
    bx lr

.thumb
.global _call_via_r1, _call_via_r7
.thumb_func
_call_via_r1:
    bx r1
.thumb_func
_call_via_r7:
    bx r7
