.syntax unified
.cpu arm7tdmi
.section .boot,"ax"
.arm
.global _start
_start:
    b reset
    .space 188
reset:
    mov r0, #0x12
    msr cpsr_c, r0
    ldr sp, =0x03007fa0
    mov r0, #0x1f
    msr cpsr_c, r0
    ldr sp, =0x02040000
    mov r0, #0
    ldr r1, =0x02000000
    ldr r2, =0x02040000
1:  str r0, [r1], #4
    cmp r1, r2
    blo 1b
    ldr r1, =0x03000000
    ldr r2, =0x03007e00
2:  str r0, [r1], #4
    cmp r1, r2
    blo 2b
    ldr r0, =main
    bx r0

.global irq_entry
irq_entry:
    push {r4, lr}
    ldr r0, =0x04000202
    mov r1, #1
    strh r1, [r0]
    ldr r4, =0x082dfa11
    mov lr, pc
    bx r4
    ldr r0, =vblanks
    ldr r1, [r0]
    add r1, r1, #1
    str r1, [r0]
    pop {r4, lr}
    bx lr
