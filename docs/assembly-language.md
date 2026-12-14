# AETHER-16 Assembly Language Guide

See also: [Architecture and ISA](architecture-and-isa.md) · [AEX Format](aex-format.md) · [README](../README.md)

## Source Rules

- One instruction or label is normally written per line.
- Mnemonics and register names are case-insensitive.
- Label and constant names are case-sensitive.
- `;` starts an end-of-line comment.
- `//` also starts an end-of-line comment.
- Blank lines are ignored.

```asm
.equ COUNT, 5

start:
    MOV R0, COUNT
loop:
    DEC R0
    JNZ loop
    HALT
```

## Registers

The CPU exposes 16 16-bit general-purpose registers:

```text
R0 R1 R2 R3 R4 R5 R6 R7 R8 R9 R10 R11 R12 R13 R14 R15
```

PC, SP, IR, flags, cycles, and halt/fault state are CPU state rather than general-purpose registers.

## Literals

| Syntax | Example |
|---|---|
| Decimal | `42`, `-1`, `+5` |
| Hexadecimal | `0x8000`, `0XFF` |
| Binary | `0b101101` |
| Character | `'A'` |
| Underscores | `0xFF_FF`, `1_000` |

Character literals contain exactly one source byte and resolve to its unsigned value. Escape sequences are not supported.

```asm
MOV R0, 'A'
```

Operands accept values from `-32768` through `65535`. Negative values are encoded using 16-bit two's-complement representation:

```text
-1     -> 0xFFFF
-32768 -> 0x8000
```

Numeric overflow and invalid digits are rejected by the assembler.

## Constants

Using `.equ`:

```asm
.equ ARR_BASE, 0x8000
.equ ELEMENT_COUNT, 5
```

Using the alternate `=` form:

```asm
ARR_BASE = 0x8000
ELEMENT_COUNT = 5
```

Forward references are resolved:

```asm
.equ LIMIT, BASE
.equ BASE, 10
```

An undefined constant or label reference produces an assembler diagnostic.

The current expression system supports only a literal or one named symbol. It does not support expressions such as `BASE+2`.

`.equ` is the only supported assembler directive. There are no data or section directives such as `.byte`, `.word`, or `.org`.

## Labels

A label ends with `:`:

```asm
loop:
```

A label represents the address of the next instruction. It can be used as a branch or jump target:

```asm
JMP start
JNZ loop
CALL function
```

Labels resolve to absolute 16-bit addresses based on the configured load address, which defaults to `0x0000`. Branch and call targets are absolute; the assembler does not generate PC-relative branches.

## Operand Forms

### Register

```asm
MOV R0, R1
ADD R0, R1
DEC R2
```

### Immediate

```asm
MOV R0, 42
ADD R1, 0x100
JMP 0x0020
```

### Direct memory

```asm
LOAD R0, [0x8000]
STORE [0x8000], R1
LOADB R2, [data]
```

Direct memory operands use a 16-bit address extension word.

### Indirect memory

```asm
LOAD R0, [R2]
STORE [R2], R0
LOADB R3, [R4]
STOREB [R4], R5
```

Indirect memory operands do not use a displacement extension word in the current implementation.

## Instruction Size

```text
Register/implicit instruction: 2 bytes
Immediate/direct instruction:  4 bytes
```

The assembler uses these sizes to calculate label addresses.

## Instruction Syntax

### System

```asm
NOP
HALT
EI
DI
IRET
SWI 0x0020
SWI R2
```

### Data transfer

```asm
MOV R0, R1
MOV R0, 42
MOVB R0, R1
MOVB R0, 0xAA
XCHG R0, R1

LOAD R0, [0x8000]
LOAD R0, [R2]
STORE [0x8000], R0
STORE [R2], R0

LOADB R0, [0x8000]
LOADB R0, [R2]
STOREB [0x8000], R0
STOREB [R2], R0
```

### Stack

```asm
PUSH R0
PUSH 0x1234
POP R0
CALL function
RET
```

### Arithmetic

```asm
ADD R0, R1
ADD R0, 2
ADC R0, R1
SUB R0, R1
SBB R0, R1
MUL R0, R1
DIV R0, R1
MOD R0, R1

INC R0
DEC R0
NEG R0

ADDB R0, R1
SUBB R0, R1
INCB R0
DECB R0
```

### Logic

```asm
AND R0, R1
OR R0, R1
XOR R0, R1
NOT R0

ANDB R0, R1
ORB R0, R1
XORB R0, R1
```

### Shift and rotate

```asm
SHL R0, R1
SHR R0, R1
SAR R0, R1
ROL R0, R1
ROR R0, R1
RCL R0, R1
RCR R0, R1
```

The second operand supplies the shift or rotate count.

### Compare and test

```asm
CMP R0, R1
CMP R0, 10
CMPB R0, R1
TEST R0, R1
TESTB R0, R1
```

### Control flow

```asm
JMP target
JZ target
JNZ target
JC target
JNC target
JN target
JNN target
JV target
JNV target
CALL target
RET
```

## Diagnostic Format

The assembler prints:

```text
file.asm:line:column: error: message
```

Example:

```text
program.asm:12:5: error: Undefined symbol 'missing'
program.asm:3:1: error: DEC expects a single register operand
```

An `.aex` image is only written when assembly succeeds.
