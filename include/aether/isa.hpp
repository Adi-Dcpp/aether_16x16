#pragma once
#include <cstdint>

namespace aether
{
    inline constexpr std::uint16_t kIsaVersion = 0x0001;
    // Architectural Registers
    enum class Reg : std::uint8_t
    {
        R0 = 0x00,
        R1 = 0x01,
        R2 = 0x02,
        R3 = 0x03,
        R4 = 0x04,
        R5 = 0x05,
        R6 = 0x06,
        R7 = 0x07,
        R8 = 0x08,
        R9 = 0x09,
        R10 = 0x0A,
        R11 = 0x0B,
        R12 = 0x0C,
        R13 = 0x0D,
        R14 = 0x0E,
        R15 = 0x0F
    };

    enum FlagBit : std::uint8_t
    {
        FLAG_ZERO = 1u << 0,     // Zero Flag
        FLAG_CARRY = 1u << 1,    // Carry Flag
        FLAG_NEGATIVE = 1u << 2, // Negative Flag
        FLAG_OVERFLOW = 1u << 3, // Overflow Flag
        FLAG_INTERRUPT = 1u << 4 // Interrupt Flag
    };

    // Word Size
    enum class Width : std::uint8_t
    {
        Bit8 = 0x00,
        Bit16 = 0x01
    };

    enum class AddrMode : std::uint8_t
    {
        RegOrImplicit = 0, // rd, rs  OR  rd (unary/stack)  OR  none (NOP/HALT/RET)
        Immediate16 = 1,   // rd, imm16  (uses 16-bit extension word)
        MemDirect = 2,     // rd, [addr16] or [addr16], rs  (uses 16-bit extension word)
        MemIndirect = 3,   // rd, [rs] or [rd], rs  (optional disp16 extension word)
    };

    enum class OpCode : std::uint8_t
    {
        // System and Machine Control Instructions
        NOP = 0x00,  // No Operation
        HALT = 0x01, // HALT the CPU
        EI = 0x02,   // Enable Interrupts
        DI = 0x03,   // Disable Interrupts
        IRET = 0x04, // Return from Interrupt
        SWI = 0x05,  // Software Interrupt

        // Data Transfer Instructions
        MOV = 0x06,    // Move Data (16-bit)
        MOVB = 0x07,   // Move Byte
        LOAD = 0x08,   // Load from Memory
        LOADB = 0x09,  // Load Byte from Memory
        STORE = 0x0A,  // Store to Memory
        STOREB = 0x0B, // Store Byte to Memory
        XCHG = 0x0C,   // Exchange Registers
        PUSH = 0x0D,   // Push to Stack
        POP = 0x0E,    // Pop from Stack

        // Arithmetic Instructions
        ADD = 0x0F,  // Add
        ADC = 0x10,  // Add with Carry
        SUB = 0x11,  // Subtract
        SBB = 0x12,  // Subtract with Borrow
        MUL = 0x13,  // Multiply
        DIV = 0x14,  // Divide
        MOD = 0x15,  // Modulus
        INC = 0x16,  // Increment
        DEC = 0x17,  // Decrement
        NEG = 0x18,  // Negate
        ADDB = 0x19, // Add Byte
        SUBB = 0x1A, // Subtract Byte
        INCB = 0x1B, // Increment Byte
        DECB = 0x1C, // Decrement Byte

        // Logical Instructions
        AND = 0x1D,  // Logical AND
        OR = 0x1E,   // Logical OR
        XOR = 0x1F,  // Logical XOR
        NOT = 0x20,  // Logical NOT
        ANDB = 0x21, // Logical AND Byte
        ORB = 0x22,  // Logical OR Byte
        XORB = 0x23, // Logical XOR Byte

        // Shift Instructions and Rotate Instructions
        SHL = 0x24, // Shift Left
        SHR = 0x25, // Shift Right
        SAR = 0x26, // Arithmetic Shift Right
        ROL = 0x27, // Rotate Left
        ROR = 0x28, // Rotate Right
        RCL = 0x29, // Rotate through Carry Left
        RCR = 0x2A, // Rotate through Carry Right

        // comparison and bit test
        CMP = 0x2B,   // Compare
        CMPB = 0x2C,  // Compare Byte
        TEST = 0x2D,  // Test
        TESTB = 0x2E, // Test Byte

        // Control Flow Instructions
        JMP = 0x2F,  // Jump
        JZ = 0x30,   // Jump if Zero
        JNZ = 0x31,  // Jump if Not Zero
        JC = 0x32,   // Jump if Carry
        JNC = 0x33,  // Jump if Not Carry
        JN = 0x34,   // Jump if Negative
        JNN = 0x35,  // Jump if Not Negative
        JV = 0x36,   // Jump if Overflow
        JNV = 0x37,  // Jump if Not Overflow
        CALL = 0x38, // Call Subroutine
        RET = 0x39,  // Return from Subroutine
    };

    [[nodiscard]] constexpr std::uint16_t encode_instruction(
        OpCode op,
        Reg rd = Reg::R0,
        Reg rs = Reg::R0,
        AddrMode mode = AddrMode::RegOrImplicit) noexcept
    {
        const auto op_bits = (static_cast<std::uint16_t>(op) & 0x3F) << 10; // 6 bits for opcode
        const auto rd_bits = (static_cast<std::uint16_t>(rd) & 0x0F) << 6;  // 4 bits for rd
        const auto rs_bits = (static_cast<std::uint16_t>(rs) & 0x0F) << 2;  // 4 bits for rs
        const auto mode_bits = static_cast<std::uint16_t>(mode) & 0x03;
        return op_bits | rd_bits | rs_bits | mode_bits;
    }

    struct DecodedInstruction
    {
        OpCode op;
        Reg rd;
        Reg rs;
        AddrMode mode;
    };

    [[nodiscard]] constexpr DecodedInstruction decode_instruction(std::uint16_t instruction) noexcept
    {
        DecodedInstruction decoded{};
        decoded.op = static_cast<OpCode>((instruction >> 10) & 0x3F);
        decoded.rd = static_cast<Reg>((instruction >> 6) & 0x0F);
        decoded.rs = static_cast<Reg>((instruction >> 2) & 0x0F);
        decoded.mode = static_cast<AddrMode>(instruction & 0x03);
        return decoded;
    }
} // namespace aether