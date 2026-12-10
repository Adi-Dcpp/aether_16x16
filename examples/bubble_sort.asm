; Bubble Sort (ascending, 5 x 16-bit words in RAM at 0x8000..0x8009)
.equ ARR_BASE, 0x8000
.equ ELEM_COUNT, 5

; --- 1. Initialize array in RAM: [34, 7, 89, 12, 5] ---
    MOV R0, 34
    STORE [0x8000], R0

    MOV R0, 7
    STORE [0x8002], R0

    MOV R0, 89
    STORE [0x8004], R0

    MOV R0, 12
    STORE [0x8006], R0

    MOV R0, 5
    STORE [0x8008], R0

; --- 2. Outer loop: pass counter R1 = ELEM_COUNT - 1 = 4 ---
    MOV R1, ELEM_COUNT
    DEC R1
    JZ  done

outer_loop:
    MOV R2, ARR_BASE     ; R2 = pointer to arr[j]
    MOV R3, R1           ; R3 = inner comparison count for this pass

inner_loop:
    ; Load arr[j] into R4 and arr[j+1] into R5
    LOAD R4, [R2]
    MOV  R6, R2
    ADD  R6, 2
    LOAD R5, [R6]

    ; Compare arr[j] with arr[j+1]:
    ; In CMP rd, rs -> FLAG_CARRY is set when rd < rs (unsigned).
    ; If arr[j] > arr[j+1], swap them.
    CMP R5, R4
    JC  do_swap

after_compare:
    ADD R2, 2            ; advance pointer to next element
    DEC R3
    JNZ inner_loop

    DEC R1
    JNZ outer_loop

done:
    HALT

do_swap:
    STORE [R2], R5       ; arr[j]     = old arr[j+1]
    STORE [R6], R4       ; arr[j + 1] = old arr[j]
    JMP after_compare