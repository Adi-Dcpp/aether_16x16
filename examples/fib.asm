; Fibonacci loop test in AETHER-16
.equ COUNT, 6

MOV R0, 0       ; prev = 0
MOV R1, 1       ; curr = 1
MOV R2, COUNT   ; loop counter = 6

loop:
    MOV R3, R0
    ADD R3, R1
    MOV R0, R1
    MOV R1, R3
    DEC R2
    JNZ loop
    HALT
HALT