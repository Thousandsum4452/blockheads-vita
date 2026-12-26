    .syntax unified
    .arm
    .text
@ CoreFoundation's CF_IS_OBJC (0x107bb0) reads the type of an object without checking for NULL. Replaces
@ "ldr r0, [r0]; lsr r0, r0, #8". For NULL it answers "an Objective-C object": the caller then sends it a
@ message, and a message to nil does nothing.
    .global patch_cf_is_objc
    .type patch_cf_is_objc, %function
patch_cf_is_objc:
    cmp     r0, #4                          @ r0 = object + 4
    beq     1f
    ldr     r0, [r0]
    lsr     r0, r0, #8
    push    {r1, r2}
    ldr     r1, =g_patch_is_objc_next
    ldr     r1, [r1]
    str     r1, [sp, #4]
    pop     {r1, pc}
1:  mov     r0, #1
    add     sp, sp, #0x30
    pop     {r4, pc}
    .ltorg
@ In the game's loader of pictures (libApplication 0x9a815c): a loop over all pixels, 60 instructions each, that joins a picture with its
@ transparency. Everything it works with is in the frame of the function (r11). patch_join_pixels() does it, and we go on behind the loop.
    .global patch_join
    .type patch_join, %function
patch_join:
    mov     r0, r11
    bl      patch_join_pixels
    ldr     r12, =g_patch_join_next
    ldr     pc, [r12]
    .ltorg
    @ -[World preRenderUpdate:fastSlowDT:cameraZ:projectionMatrix:] has a matrix and more on the stack, so nothing of that is touched here.
    .global sky_before_picture
    .type sky_before_picture, %function
sky_before_picture:
    push    {r0, r1, r2, r3, r4, lr}
    bl      sky_before
    pop     {r0, r1, r2, r3, r4, lr}
    ldr     r12, =g_sky_go_on
    ldr     r12, [r12]
    bx      r12
    .ltorg
@ Three places in -[World render:cameraZ:projectionMatrix:pinchScale:] (behind.c): each replaces two instructions that end or begin with a call,
@ so the registers a call may change are free, and lr is saved by the function.
    .macro place name
    .global \name
    .type \name, %function
\name:
    bl      \name\()_c
    mov     r0, #1                          @ behind_end stands for "movw r0, #1" too; the code after the others sets r0 itself
    ldr     r12, =g_\name\()_next
    ldr     r12, [r12]
    bx      r12
    .ltorg
    .endm
    place   behind_from
    place   behind_end
    place   behind_show

.section .note.GNU-stack,"",%progbits
