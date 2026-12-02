#pragma once
#include <cstdint>
#include <string_view>


namespace aether {
    inline constexpr std::uint16_t kIsaVersion = 0x0001; 
    //Architectural Registers
    enum class Reg : std::uint8_t {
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

    enum FlagBit : std::uint8_t {
        FLAG_ZERO = 1u << 0, // Zero Flag
        FLAG_CARRY = 1u << 1, // Carry Flag
        FLAG_NEGATIVE = 1u << 2, // Negative Flag
        FLAG_OVERFLOW = 1u << 3, // Overflow Flag
        FLAG_INTERRUPT = 1u << 4 // Interrupt Flag
    };

    //Word Size
    enum Width : std::uint8_t {
        WIDTH_8BIT = 0x00,
        WIDTH_16BIT = 0x01
    };

    enum class AddressingMode : std::uint8_t {
        IMMEDIATE =  0x00,
        REGISTER_DIRECT = 0x01,
        REGISTER_INDIRECT = 0x02,
        IMPLIED = 0x03,
        MEMORY_DIRECT = 0x04,
        IMMEDIATE16 = 0x05
    };

    enum class OpCode : std::uint8_t {
        //System and Machine Control Instructions   
        NOP = 0x00, // No Operation
        HALT = 0x01, // HALT the CPU
        EI = 0x02, // Enable Interrupts
        DI = 0x03, // Disable Interrupts
        IRET = 0x04, // Return from Interrupt
        SWI = 0x05, // Software Interrupt

        //Data Transfer Instructions
        MOV = 0x06, // Move Data (16-bit)
        MOVB = 0x08, // Move Byte
        LOAD = 0x09, // Load from Memory
        LOADB = 0x0A, // Load Byte from Memory
        STORE = 0x0B, // Store to Memory
        STOREB = 0x0C, // Store Byte to Memory
        XCHG = 0x0D, // Exchange Registers
        PUSH = 0x0E, // Push to Stack
        POP = 0x0F, // Pop from Stack
        
        //Arithmetic Instructions
        ADD = 0x10, // Add
        ADC = 0x11, // Add with Carry
        SUB = 0x12, // Subtract
        SBB = 0x13, // Subtract with Borrow
        MUL = 0x14, // Multiply
        DIV = 0x15, // Divide
        MOD = 0x16, // Modulus
        INC = 0x17, // Increment
        DEC = 0x18, // Decrement
        NEG = 0x19, // Negate
        ADDB = 0x1A, // Add Byte
        SUBB = 0x1B, // Subtract Byte
        INCB = 0x1C, // Increment Byte
        DECB = 0x1D, // Decrement Byte

        //Logical Instructions
        AND = 0x1E, //Logical AND
        OR = 0x1F, //Logical OR
        XOR = 0x20, //Logical XOR
        NOT = 0x21, //Logical NOT
        ANDB = 0x22, //Logical AND Byte
        ORB = 0x23, //Logical OR Byte
        XORB = 0x24, //Logical XOR Byte

        //Shift Instructions and Rotate Instructions
        SHL = 0x25, //Shift Left
        SHR = 0x26, //Shift Right

    };

}