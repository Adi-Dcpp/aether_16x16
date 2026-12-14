# AETHER-16 Architecture and ISA Reference

See also: [Assembly Language Guide](assembly-language.md) · [AEX Format](aex-format.md) · [README](../README.md)

## Architectural Summary

AETHER-16 is a 16-bit, little-endian CPU emulator.

- 16 16-bit general-purpose registers
- 16-bit program counter
- 16-bit stack pointer
- 16-bit instruction register
- 8-bit flags register
- 64 KiB address space
- 16-bit instruction words
- Optional 16-bit extension words

## CPU State

| State | Size | Reset value |
|---|---:|---:|
| `R0`-`R15` | 16-bit each | `0x0000` |
| PC | 16-bit | `0x0000` after CPU reset |
| SP | 16-bit | `0xEFFF` |
| IR | 16-bit | `0x0000` |
| FLAGS | 8-bit | `0x00` |
| cycles | 64-bit | `0` |
| halted | boolean | false |
| fault | fault structure | none |

CPU reset sets PC to `0x0000`. The CLI and GUI set PC to the executable entry point when starting or resetting a loaded program.

## Registers

The general-purpose registers are:

```text
R0 R1 R2 R3 R4 R5 R6 R7 R8 R9 R10 R11 R12 R13 R14 R15
```

The stack pointer initially points to `0xEFFF`.

The architecture does not reserve a register for the stack or frame pointer.

## Flags

| Bit | Name | Value |
|---:|---|---:|
| 0 | `ZERO` | `0x01` |
| 1 | `CARRY` | `0x02` |
| 2 | `NEGATIVE` | `0x04` |
| 3 | `OVERFLOW` | `0x08` |
| 4 | `INTERRUPT` | `0x10` |

Other flag bits are cleared.

| Flag | Typical meaning |
|---|---|
| ZERO | Result or compared value is zero |
| CARRY | Unsigned arithmetic carry/borrow or shift carry |
| NEGATIVE | Result bit 15 or low byte bit 7 is set |
| OVERFLOW | Signed 16-bit or signed 8-bit overflow |
| INTERRUPT | Interrupt-enable state |

Arithmetic and logic instructions update flags. `MOV`, `LOAD`, `STORE`, and branch instructions do not generally update arithmetic flags.

`EI` and `DI` set and clear the interrupt-enable flag. The emulator does not currently implement external interrupt delivery; `SWI` and `IRET` are explicit instructions.

## Memory Map

| Region | Range | Size | Read | Write |
|---|---|---:|---|---|
| Flash | `0x0000-0x7FFF` | 32 KiB | Yes | Fault |
| RAM | `0x8000-0xEFFF` | 28 KiB | Yes | Yes |
| MMIO | `0xF000-0xFFFF` | 4 KiB | Yes | Yes |

The memory array is 64 KiB and is zero-initialized.

Flash is implemented as a read-only region in the emulator. Loading executable code writes into memory but does not use the normal write API.

RAM is available for program data.

The MMIO region is currently addressable memory. This implementation does not provide virtual peripherals or special MMIO devices.

## Byte and Word Access

Memory is little-endian.

Example word value `0x1234`:

```text
address 0x8000: 34
address 0x8001: 12
```

`LOAD` and `STORE` access 16 bits.

`LOADB` and `STOREB` access 8 bits.

## Memory Faults

| Fault | Meaning |
|---|---|
| AddressWraparound | A 16-bit access reaches beyond `0xFFFF` |
| RegionStraddle | A 16-bit access crosses Flash/RAM/MMIO boundaries |
| WriteToReadOnly | A write was attempted in Flash |

`read16(0xFFFF)` is invalid because the second byte cannot be read in the address space.

A 16-bit access at `0x7FFF` crosses from Flash into RAM and faults.

A 16-bit access at `0xEFFF` crosses from RAM into MMIO and faults.

## Instruction Word Format

Every base instruction is 16 bits:

```text
 15      10 9       6 5       2 1  0
+----------+---------+---------+----+
| opcode   | rd      | rs      |mode|
+----------+---------+---------+----+
```

| Field | Bits | Value |
|---|---:|---|
| Opcode | 15-10 | 6-bit opcode |
| RD | 9-6 | Destination or first register |
| RS | 5-2 | Source or second register |
| Address mode | 1-0 | Addressing mode |

The base word is little-endian in `.aex` files.

## Addressing Modes

| Mode | Value | Meaning |
|---|---:|---|
| `RegOrImplicit` | 0 | Register, unary, stack, or no operand |
| `Immediate16` | 1 | 16-bit immediate extension word |
| `MemDirect` | 2 | 16-bit direct address extension word |
| `MemIndirect` | 3 | Address is held in a register |

An instruction with `Immediate16` or `MemDirect` consumes an additional 16-bit extension word. This advances PC by 4 bytes.

## Addressing Examples

```asm
MOV R0, R1          ; RegOrImplicit
MOV R0, 42          ; Immediate16
LOAD R0, [0x8000]   ; MemDirect
LOAD R0, [R2]       ; MemIndirect
STORE [R2], R0      ; MemIndirect
```

## CPU Execution

The CPU fetches one 16-bit instruction from PC.

If the instruction has an extension word, it fetches the next 16-bit word.

PC advances after successful execution:

```text
Register/implicit instruction: +2
Immediate/direct instruction:  +4
Branch or jump:                 set by target
Call:                           set by target
RET:                            restored from stack
HALT:                           PC advances to next word, then halt
```

Execution stops:

- After `HALT`
- On a CPU fault
- On a bus fault
- After the CLI execution limit (10 million instructions) or the GUI Run limit (100,000 instructions per action)

## Stack Behavior

The initial SP is `0xEFFF`.

Push behavior:

```text
SP = SP - 2
write16(SP, value)
```

Pop behavior:

```text
value = read16(SP)
SP = SP + 2
```

The stack grows toward lower addresses.

`CALL` pushes the address of the instruction after the call, then branches to the target.

`RET` pops the return address.

`SWI` pushes the return PC and saved flags, then branches to the software-interrupt vector.

`IRET` pops saved flags and return PC, restoring both.

## Opcode Reference

### System and Control

| Opcode | Syntax | Behavior |
|---|---|---|
| `NOP` | `NOP` | Advance PC; no state change |
| `HALT` | `HALT` | Set halted; advance PC |
| `EI` | `EI` | Set the interrupt flag |
| `DI` | `DI` | Clear the interrupt flag |
| `SWI` | `SWI target` | Push next PC and flags, clear interrupt flag, jump to target |
| `IRET` | `IRET` | Pop saved flags and return PC |
| `JMP` | `JMP target` | Set PC to target |
| `JZ` | `JZ target` | Jump if ZERO is set |
| `JNZ` | `JNZ target` | Jump if ZERO is clear |
| `JC` | `JC target` | Jump if CARRY is set |
| `JNC` | `JNC target` | Jump if CARRY is clear |
| `JN` | `JN target` | Jump if NEGATIVE is set |
| `JNN` | `JNN target` | Jump if NEGATIVE is clear |
| `JV` | `JV target` | Jump if OVERFLOW is set |
| `JNV` | `JNV target` | Jump if OVERFLOW is clear |
| `CALL` | `CALL target` | Push next PC and jump |
| `RET` | `RET` | Pop return address and jump |

### Data Transfer

| Opcode | Syntax | Behavior |
|---|---|---|
| `MOV` | `MOV rd, rs_or_imm` | Copy 16-bit value |
| `MOVB` | `MOVB rd, rs_or_imm` | Replace low byte of destination; preserve high byte |
| `LOAD` | `LOAD rd, [address_or_rs]` | Load 16-bit memory word |
| `LOADB` | `LOADB rd, [address_or_rs]` | Load 8-bit memory byte |
| `STORE` | `STORE [address_or_rd], rs` | Store 16-bit register value |
| `STOREB` | `STOREB [address_or_rd], rs` | Store low byte of register |
| `XCHG` | `XCHG rd, rs` | Exchange two register values |
| `PUSH` | `PUSH rs_or_imm` | Push value onto stack |
| `POP` | `POP rd` | Pop value into register |

Direct memory operands use the 16-bit extension word.

Indirect memory operands use the register named in RS for loads and the register named in RD for stores.

### Arithmetic

| Opcode | Syntax | Behavior |
|---|---|---|
| `ADD` | `ADD rd, rs_or_imm` | Unsigned/signed 16-bit addition |
| `ADC` | `ADC rd, rs_or_imm` | Addition plus CARRY |
| `SUB` | `SUB rd, rs_or_imm` | `rd = rd - value` |
| `SBB` | `SBB rd, rs_or_imm` | Subtraction minus CARRY |
| `MUL` | `MUL rd, rs_or_imm` | Unsigned 16-bit multiply; low 16 bits stored |
| `DIV` | `DIV rd, rs_or_imm` | Unsigned quotient stored in RD; remainder is not retained |
| `MOD` | `MOD rd, rs_or_imm` | Unsigned remainder stored in RD |
| `INC` | `INC rd` | Add 1 |
| `DEC` | `DEC rd` | Subtract 1 |
| `NEG` | `NEG rd` | Two's-complement negate |
| `ADDB` | `ADDB rd, rs_or_imm` | Add low bytes; preserve destination high byte |
| `SUBB` | `SUBB rd, rs_or_imm` | Subtract low bytes; preserve destination high byte |
| `INCB` | `INCB rd` | Increment low byte; preserve high byte |
| `DECB` | `DECB rd` | Decrement low byte; preserve high byte |

Division by zero sets `DivideByZero`.

`DIV` stores only the quotient in the destination register.

### Logic

| Opcode | Syntax | Behavior |
|---|---|---|
| `AND` | `AND rd, rs_or_imm` | 16-bit bitwise AND |
| `OR` | `OR rd, rs_or_imm` | 16-bit bitwise OR |
| `XOR` | `XOR rd, rs_or_imm` | 16-bit bitwise XOR |
| `NOT` | `NOT rd` | 16-bit bitwise complement |
| `ANDB` | `ANDB rd, rs_or_imm` | Bytewise AND on low bytes |
| `ORB` | `ORB rd, rs_or_imm` | Bytewise OR on low bytes |
| `XORB` | `XORB rd, rs_or_imm` | Bytewise XOR on low bytes |

16-bit logic operations update ZERO and NEGATIVE and clear CARRY and OVERFLOW. Byte logic operations operate on low bytes.

### Compare and Test

| Opcode | Syntax | Behavior |
|---|---|---|
| `CMP` | `CMP rd, rs_or_imm` | Compare 16-bit values by subtraction without changing RD |
| `CMPB` | `CMPB rd, rs_or_imm` | Compare low bytes without changing RD |
| `TEST` | `TEST rd, rs_or_imm` | 16-bit AND for flags without changing RD |
| `TESTB` | `TESTB rd, rs_or_imm` | Low-byte AND for flags without changing RD |

For `CMP rd, rs`:

- ZERO is set when the values are equal.
- CARRY is set when `rd < rs` for unsigned comparison.
- NEGATIVE reflects the subtraction result.

For an ascending comparison of adjacent values (`R4` is the left value and
`R5` the right), `CMP R5, R4` followed by `JC` branches when the left value
is greater than the right.

### Shifts and Rotates

| Opcode | Syntax | Behavior |
|---|---|---|
| `SHL` | `SHL rd, rs_or_imm` | Logical left shift |
| `SHR` | `SHR rd, rs_or_imm` | Logical right shift |
| `SAR` | `SAR rd, rs_or_imm` | Arithmetic right shift |
| `ROL` | `ROL rd, rs_or_imm` | Rotate left |
| `ROR` | `ROR rd, rs_or_imm` | Rotate right |
| `RCL` | `RCL rd, rs_or_imm` | Rotate left through carry |
| `RCR` | `RCR rd, rs_or_imm` | Rotate right through carry |

`SHL`, `SHR`, `SAR`, `ROL`, and `ROR` use the low 4 bits of the count.

`RCL` and `RCR` use the count modulo 17.

A count of zero preserves the previous carry flag for shift operations.

## Complete Opcode Table

| Hex | Numeric | Opcode |
|---:|---:|---|
| `0x00` | 0 | NOP |
| `0x01` | 1 | HALT |
| `0x02` | 2 | EI |
| `0x03` | 3 | DI |
| `0x04` | 4 | IRET |
| `0x05` | 5 | SWI |
| `0x06` | 6 | MOV |
| `0x07` | 7 | MOVB |
| `0x08` | 8 | LOAD |
| `0x09` | 9 | LOADB |
| `0x0A` | 10 | STORE |
| `0x0B` | 11 | STOREB |
| `0x0C` | 12 | XCHG |
| `0x0D` | 13 | PUSH |
| `0x0E` | 14 | POP |
| `0x0F` | 15 | ADD |
| `0x10` | 16 | ADC |
| `0x11` | 17 | SUB |
| `0x12` | 18 | SBB |
| `0x13` | 19 | MUL |
| `0x14` | 20 | DIV |
| `0x15` | 21 | MOD |
| `0x16` | 22 | INC |
| `0x17` | 23 | DEC |
| `0x18` | 24 | NEG |
| `0x19` | 25 | ADDB |
| `0x1A` | 26 | SUBB |
| `0x1B` | 27 | INCB |
| `0x1C` | 28 | DECB |
| `0x1D` | 29 | AND |
| `0x1E` | 30 | OR |
| `0x1F` | 31 | XOR |
| `0x20` | 32 | NOT |
| `0x21` | 33 | ANDB |
| `0x22` | 34 | ORB |
| `0x23` | 35 | XORB |
| `0x24` | 36 | SHL |
| `0x25` | 37 | SHR |
| `0x26` | 38 | SAR |
| `0x27` | 39 | ROL |
| `0x28` | 40 | ROR |
| `0x29` | 41 | RCL |
| `0x2A` | 42 | RCR |
| `0x2B` | 43 | CMP |
| `0x2C` | 44 | CMPB |
| `0x2D` | 45 | TEST |
| `0x2E` | 46 | TESTB |
| `0x2F` | 47 | JMP |
| `0x30` | 48 | JZ |
| `0x31` | 49 | JNZ |
| `0x32` | 50 | JC |
| `0x33` | 51 | JNC |
| `0x34` | 52 | JN |
| `0x35` | 53 | JNN |
| `0x36` | 54 | JV |
| `0x37` | 55 | JNV |
| `0x38` | 56 | CALL |
| `0x39` | 57 | RET |

## CPU Faults

| Fault | Meaning |
|---|---|
| `None` | Execution is valid |
| `IllegalOpcode` | Opcode field does not contain a valid implemented instruction |
| `UnsupportedAddrMode` | Instruction was used with an invalid addressing mode |
| `DivideByZero` | `DIV` or `MOD` received zero |
| `BusError` | Memory bus fault |

A fault report contains:

- Faulting PC
- Opcode
- CPU fault code
- Optional memory bus fault

## Execution Cycle Counts

The CPU state includes a cycle count. It is incremented according to:

| Instruction family | Cycles |
|---|---:|
| NOP, HALT, EI, DI, INC, DEC, NEG, NOT, INCB, DECB, XCHG | 1 |
| MOV/ALU/branch register form | 1 |
| MOV/ALU/branch immediate form | 2 |
| MUL register form | 2 |
| MUL immediate form | 3 |
| DIV/MOD register form | 3 |
| DIV/MOD immediate form | 4 |
| PUSH/POP register form | 2 |
| PUSH/POP immediate form | 3 |
| CALL/SWI register form | 3 |
| CALL/SWI immediate form | 4 |
| RET/IRET | 3 |
| LOAD/STORE register indirect form | 2 |
| LOAD/STORE direct form | 3 |

Cycle counts are emulator timing metadata, not verified silicon measurements.
