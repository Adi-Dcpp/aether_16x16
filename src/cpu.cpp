#include "aether/cpu.hpp"

#include <algorithm>
#include <cstdint>
#include <utility>

namespace aether::cpu
{
    namespace
    {
        // Helper Functions

        [[nodiscard]] constexpr memory::BusFault make_no_bus_fault(
            std::uint16_t address = 0,
            memory::AccessType access = memory::AccessType::Read,
            memory::AccessWidth width = memory::AccessWidth::Byte8) noexcept
        {
            return memory::BusFault{
                .code = memory::BusFaultCode::None,
                .address = address,
                .access = access,
                .width = width,
            };
        }

        constexpr std::size_t reg_index(Reg reg) noexcept
        {
            return static_cast<std::size_t>(reg);
        }

        [[nodiscard]] constexpr CpuFault make_cpu_fault(
            CpuFaultCode code,
            std::uint16_t pc,
            OpCode opcode,
            memory::BusFault bus_fault = make_no_bus_fault()) noexcept
        {
            return CpuFault{
                .code = code,
                .pc = pc,
                .opcode = opcode,
                .bus_fault = bus_fault,
            };
        }

        [[nodiscard]] constexpr std::uint8_t compute_add_flags(
            std::uint16_t lhs,
            std::uint16_t rhs,
            std::uint16_t result,
            std::uint32_t sum32,
            std::uint8_t prev_flags) noexcept
        {
            std::uint8_t flags = prev_flags & (FLAG_INTERRUPT);
            if (result == 0)
                flags |= FLAG_ZERO;
            if (result & 0x8000)
                flags |= FLAG_NEGATIVE;
            if (sum32 > 0xFFFF)
                flags |= FLAG_CARRY;
            if (((lhs ^ rhs) & 0x8000) == 0 && ((lhs ^ result) & 0x8000) != 0)
                flags |= FLAG_OVERFLOW;
            return flags;
        }

        [[nodiscard]] constexpr std::uint8_t compute_sub_flags(
            std::uint16_t lhs,
            std::uint16_t rhs,
            std::uint16_t result,
            std::uint8_t prev_flags) noexcept
        {
            std::uint8_t flags = prev_flags & (FLAG_INTERRUPT);
            if (result == 0u)
            {
                flags = static_cast<std::uint8_t>(flags | FLAG_ZERO);
            }
            if ((result & 0x8000u) != 0u)
            {
                flags = static_cast<std::uint8_t>(flags | FLAG_NEGATIVE);
            }
            if (lhs < rhs)
            {
                flags = static_cast<std::uint8_t>(flags | FLAG_CARRY);
            }
            if (((lhs ^ rhs) & (lhs ^ result) & 0x8000u) != 0u)
            {
                flags = static_cast<std::uint8_t>(flags | FLAG_OVERFLOW);
            }
            return flags;
        }

        [[nodiscard]] constexpr bool resolve_operand16(
            AddrMode mode,
            const std::array<std::uint16_t, 16> &regs,
            Reg rs,
            std::uint16_t imm16,
            std::uint16_t &out_value) noexcept
        {
            switch (mode)
            {
            case AddrMode::RegOrImplicit:
                out_value = regs[reg_index(rs)];
                return true;
            case AddrMode::Immediate16:
                out_value = imm16;
                return true;
            default:
                return false; // Unsupported addressing mode for this operation
            }
        }

        [[nodiscard]] constexpr std::uint64_t instruction_cycles(OpCode op, AddrMode mode) noexcept
        {
            switch (op)
            {
            // Single-cycle register / implicit operations (2-byte base word)
            case OpCode::NOP:
            case OpCode::HALT:
            case OpCode::EI:
            case OpCode::DI:
            case OpCode::INC:
            case OpCode::DEC:
            case OpCode::NEG:
            case OpCode::NOT:
            case OpCode::INCB:
            case OpCode::DECB:
            case OpCode::XCHG:
                return 1u;

            // 1 cycle for register/implicit, 2 cycles when fetching a 16-bit extension word
            case OpCode::MOV:
            case OpCode::MOVB:
            case OpCode::ADD:
            case OpCode::ADC:
            case OpCode::SUB:
            case OpCode::SBB:
            case OpCode::ADDB:
            case OpCode::SUBB:
            case OpCode::AND:
            case OpCode::OR:
            case OpCode::XOR:
            case OpCode::ANDB:
            case OpCode::ORB:
            case OpCode::XORB:
            case OpCode::CMP:
            case OpCode::CMPB:
            case OpCode::TEST:
            case OpCode::TESTB:
            case OpCode::SHL:
            case OpCode::SHR:
            case OpCode::SAR:
            case OpCode::ROL:
            case OpCode::ROR:
            case OpCode::RCL:
            case OpCode::RCR:
            case OpCode::JMP:
            case OpCode::JZ:
            case OpCode::JNZ:
            case OpCode::JC:
            case OpCode::JNC:
            case OpCode::JN:
            case OpCode::JNN:
            case OpCode::JV:
            case OpCode::JNV:
                return (mode == AddrMode::Immediate16) ? 2u : 1u;

            // Multiply / Divide / Modulus
            case OpCode::MUL:
                return (mode == AddrMode::Immediate16) ? 3u : 2u;
            case OpCode::DIV:
            case OpCode::MOD:
                return (mode == AddrMode::Immediate16) ? 4u : 3u;

            // Stack & interrupt frame operations
            case OpCode::PUSH:
            case OpCode::POP:
                return (mode == AddrMode::Immediate16) ? 3u : 2u;
            case OpCode::CALL:
            case OpCode::SWI:
                return (mode == AddrMode::Immediate16) ? 4u : 3u;
            case OpCode::RET:
                return 3u;
            case OpCode::IRET:
                return 3u;

            // Memory load / store (MemDirect fetches an extra 16-bit address word)
            case OpCode::LOAD:
            case OpCode::LOADB:
            case OpCode::STORE:
            case OpCode::STOREB:
                return (mode == AddrMode::MemDirect) ? 3u : 2u;

            default:
                return 1u;
            }
        }

        [[nodiscard]] constexpr std::uint8_t compute_adc_flags(
            std::uint16_t lhs,
            std::uint16_t rhs,
            std::uint16_t result,
            std::uint32_t sum32,
            std::uint8_t prev_flags) noexcept
        {
            std::uint8_t flags = static_cast<std::uint8_t>(prev_flags & FLAG_INTERRUPT);
            if (result == 0u)
            {
                flags = static_cast<std::uint8_t>(flags | FLAG_ZERO);
            }
            if (sum32 > 0xFFFFu)
            {
                flags = static_cast<std::uint8_t>(flags | FLAG_CARRY);
            }
            if ((result & 0x8000u) != 0u)
            {
                flags = static_cast<std::uint8_t>(flags | FLAG_NEGATIVE);
            }
            if (((~(lhs ^ rhs) & (lhs ^ result)) & 0x8000u) != 0u)
            {
                flags = static_cast<std::uint8_t>(flags | FLAG_OVERFLOW);
            }
            return flags;
        }

        [[nodiscard]] constexpr std::uint8_t compute_sbb_flags(
            std::uint16_t lhs,
            std::uint16_t rhs,
            std::uint16_t result,
            std::uint16_t borrow,
            std::uint8_t prev_flags) noexcept
        {
            std::uint8_t flags = static_cast<std::uint8_t>(prev_flags & FLAG_INTERRUPT);
            if (result == 0u)
            {
                flags = static_cast<std::uint8_t>(flags | FLAG_ZERO);
            }
            if (lhs < (rhs + borrow))
            {
                flags = static_cast<std::uint8_t>(flags | FLAG_CARRY);
            }
            if (result & 0x8000u)
            {
                flags = static_cast<std::uint8_t>(flags | FLAG_NEGATIVE);
            }
            if (((((lhs ^ rhs) & (lhs ^ result))) & 0x8000u) != 0u)
            {
                flags = static_cast<std::uint8_t>(flags | FLAG_OVERFLOW);
            }
            return flags;
        }

        [[nodiscard]] constexpr std::uint8_t compute_inc_flags(
            std::uint16_t lhs,
            std::uint16_t result,
            std::uint8_t prev_flags) noexcept
        {
            std::uint8_t flags = static_cast<std::uint8_t>(prev_flags & (FLAG_INTERRUPT | FLAG_CARRY));
            if (result == 0u)
            {
                flags = static_cast<std::uint8_t>(flags | FLAG_ZERO);
            }
            if (result & 0x8000u)
            {
                flags = static_cast<std::uint8_t>(flags | FLAG_NEGATIVE);
            }
            if (lhs == 0x7FFFu && result == 0x8000u)
            {
                flags = static_cast<std::uint8_t>(flags | FLAG_OVERFLOW);
            }
            return flags;
        }

        [[nodiscard]] constexpr std::uint8_t compute_dec_flags(
            std::uint16_t lhs,
            std::uint16_t result,
            std::uint8_t prev_flags) noexcept
        {
            std::uint8_t flags = static_cast<std::uint8_t>(prev_flags & (FLAG_INTERRUPT | FLAG_CARRY));
            if (result == 0u)
            {
                flags = static_cast<std::uint8_t>(flags | FLAG_ZERO);
            }
            if ((result & 0x8000u) != 0u)
            {
                flags = static_cast<std::uint8_t>(flags | FLAG_NEGATIVE);
            }
            if (lhs == 0x8000u)
            {
                flags = static_cast<std::uint8_t>(flags | FLAG_OVERFLOW);
            }
            return flags;
        }

        [[nodiscard]] constexpr std::uint8_t compute_neg_flags(
            std::uint16_t lhs,
            std::uint16_t result,
            std::uint8_t prev_flags) noexcept
        {
            std::uint8_t flags = static_cast<std::uint8_t>(prev_flags & FLAG_INTERRUPT);
            if (result == 0u)
            {
                flags = static_cast<std::uint8_t>(flags | FLAG_ZERO);
            }
            if ((result & 0x8000) != 0u)
            {
                flags = static_cast<std::uint8_t>(flags | FLAG_NEGATIVE);
            }
            if (lhs == 0x0000u)
            {
                flags = static_cast<std::uint8_t>(flags | FLAG_CARRY);
            }
            if (lhs == 0x8000u)
            {
                flags = static_cast<std::uint8_t>(flags | FLAG_OVERFLOW);
            }
            return flags;
        }

        [[nodiscard]] constexpr std::uint8_t compute_logic_flags(
            std::uint16_t result,
            std::uint8_t prev_flags) noexcept
        {
            std::uint8_t flags = static_cast<std::uint8_t>(prev_flags & FLAG_INTERRUPT);
            if (result == 0u)
            {
                flags = static_cast<std::uint8_t>(flags | FLAG_ZERO);
            }
            if ((result & 0x8000u) != 0u)
            {
                flags = static_cast<std::uint8_t>(flags | FLAG_NEGATIVE);
            }
            return flags; // FLAG_CARRY and FLAG_OVERFLOW cleared to 0
        }

        [[nodiscard]] constexpr std::uint8_t compute_not_flags(
            std::uint16_t result,
            std::uint8_t prev_flags) noexcept
        {
            std::uint8_t flags = static_cast<std::uint8_t>(prev_flags & (FLAG_INTERRUPT));
            if (result == 0u)
            {
                flags = static_cast<std::uint8_t>(flags | FLAG_ZERO);
            }
            if ((result & 0x8000u) != 0u)
            {
                flags = static_cast<std::uint8_t>(flags | FLAG_NEGATIVE);
            }
            return flags;
        }

        [[nodiscard]] constexpr bool resolve_branch_target(
            AddrMode mode,
            const std::array<std::uint16_t, 16> &regs,
            Reg rd,
            std::uint16_t imm16,
            std::uint16_t &out_target) noexcept
        {
            switch (mode)
            {
            case AddrMode::RegOrImplicit:
                out_target = regs[reg_index(rd)];
                return true;
            case AddrMode::Immediate16:
                out_target = imm16;
                return true;
            default:
                return false; // Unsupported addressing mode for branch instructions
            }
        }

        [[nodiscard]] constexpr bool is_branch_taken(OpCode op, std::uint8_t flags) noexcept
        {
            switch (op)
            {
            case OpCode::JZ:
                return (flags & FLAG_ZERO) != 0u;
            case OpCode::JNZ:
                return (flags & FLAG_ZERO) == 0u;
            case OpCode::JC:
                return (flags & FLAG_CARRY) != 0u;
            case OpCode::JNC:
                return (flags & FLAG_CARRY) == 0u;
            case OpCode::JN:
                return (flags & FLAG_NEGATIVE) != 0u;
            case OpCode::JNN:
                return (flags & FLAG_NEGATIVE) == 0u;
            case OpCode::JV:
                return (flags & FLAG_OVERFLOW) != 0u;
            case OpCode::JNV:
                return (flags & FLAG_OVERFLOW) == 0u;
            default:
                return false; // Not a conditional branch instruction
            }
        }

        [[nodiscard]] bool push16(
            memory::Memory &mem,
            std::uint16_t &sp,
            std::uint16_t value,
            memory::BusFault &out_fault) noexcept
        {
            const std::uint16_t next_sp = static_cast<std::uint16_t>(sp - 2u);
            const memory::BusFault write_result = mem.write16(next_sp, value);
            if (!write_result.ok())
            {
                out_fault = write_result.access == memory::AccessType::Write ? write_result : make_no_bus_fault(next_sp, memory::AccessType::Write, memory::AccessWidth::Word16);
                return false;
            }
            sp = next_sp;
            return true;
        }

        [[nodiscard]] bool pop16(
            memory::Memory &mem,
            std::uint16_t &sp,
            std::uint16_t &out_value,
            memory::BusFault &out_fault) noexcept
        {
            const memory::ReadResult read_result = mem.read16(sp);
            if (!read_result.ok())
            {
                out_fault = read_result.fault;
                return false;
            }
            out_value = read_result.value;
            sp = static_cast<std::uint16_t>(sp + 2u);
            return true;
        }

        [[nodiscard]] constexpr std::uint8_t compute_add8_flags(
            std::uint8_t lhs,
            std::uint8_t rhs,
            std::uint8_t result,
            std::uint16_t sum16,
            std::uint8_t prev_flags) noexcept
        {
            std::uint8_t flags = static_cast<std::uint8_t>(prev_flags & FLAG_INTERRUPT);
            if (result == 0u)
            {
                flags = static_cast<std::uint8_t>(flags | FLAG_ZERO);
            }
            if (sum16 > 0xFFu)
            {
                flags = static_cast<std::uint8_t>(flags | FLAG_CARRY);
            }
            if ((result & 0x80u) != 0u)
            {
                flags = static_cast<std::uint8_t>(flags | FLAG_NEGATIVE);
            }
            if (((~(lhs ^ rhs) & (lhs ^ result)) & 0x80u) != 0u)
            {
                flags = static_cast<std::uint8_t>(flags | FLAG_OVERFLOW);
            }
            return flags;
        }

        [[nodiscard]] constexpr std::uint8_t compute_sub8_flags(
            std::uint8_t lhs,
            std::uint8_t rhs,
            std::uint8_t result,
            std::uint8_t prev_flags) noexcept
        {
            std::uint8_t flags = static_cast<std::uint8_t>(prev_flags & FLAG_INTERRUPT);
            if (result == 0u)
            {
                flags = static_cast<std::uint8_t>(flags | FLAG_ZERO);
            }
            if ((result & 0x80u) != 0u)
            {
                flags = static_cast<std::uint8_t>(flags | FLAG_NEGATIVE);
            }
            if (lhs < rhs)
            {
                flags = static_cast<std::uint8_t>(flags | FLAG_CARRY);
            }
            if ((((lhs ^ rhs) & (lhs ^ result)) & 0x80u) != 0u)
            {
                flags = static_cast<std::uint8_t>(flags | FLAG_OVERFLOW);
            }
            return flags;
        }

        [[nodiscard]] constexpr std::uint8_t compute_inc8_flags(
            std::uint8_t lhs,
            std::uint8_t result,
            std::uint8_t prev_flags) noexcept
        {
            std::uint8_t flags = static_cast<std::uint8_t>(prev_flags & (FLAG_INTERRUPT | FLAG_CARRY));
            if (result == 0u)
            {
                flags = static_cast<std::uint8_t>(flags | FLAG_ZERO);
            }
            if ((result & 0x80u) != 0u)
            {
                flags = static_cast<std::uint8_t>(flags | FLAG_NEGATIVE);
            }
            if (lhs == 0x7Fu)
            {
                flags = static_cast<std::uint8_t>(flags | FLAG_OVERFLOW);
            }
            return flags;
        }

        [[nodiscard]] constexpr std::uint8_t compute_dec8_flags(
            std::uint8_t lhs,
            std::uint8_t result,
            std::uint8_t prev_flags) noexcept
        {
            std::uint8_t flags = static_cast<std::uint8_t>(prev_flags & (FLAG_INTERRUPT | FLAG_CARRY));
            if (result == 0u)
            {
                flags = static_cast<std::uint8_t>(flags | FLAG_ZERO);
            }
            if ((result & 0x80u) != 0u)
            {
                flags = static_cast<std::uint8_t>(flags | FLAG_NEGATIVE);
            }
            if (lhs == 0x80u)
            {
                flags = static_cast<std::uint8_t>(flags | FLAG_OVERFLOW);
            }
            return flags;
        }

        [[nodiscard]] constexpr std::uint8_t compute_logic8_flags(
            std::uint8_t result,
            std::uint8_t prev_flags) noexcept
        {
            std::uint8_t flags = static_cast<std::uint8_t>(prev_flags & FLAG_INTERRUPT);
            if (result == 0u)
            {
                flags = static_cast<std::uint8_t>(flags | FLAG_ZERO);
            }
            if ((result & 0x80u) != 0u)
            {
                flags = static_cast<std::uint8_t>(flags | FLAG_NEGATIVE);
            }
            return flags; // FLAG_CARRY and FLAG_OVERFLOW cleared to 0
        }

        [[nodiscard]] constexpr std::uint8_t compute_mul_flags(
            std::uint16_t result,
            std::uint32_t product32,
            std::uint8_t prev_flags) noexcept
        {
            std::uint8_t flags = static_cast<std::uint8_t>(prev_flags & FLAG_INTERRUPT);
            if (result == 0u)
            {
                flags = static_cast<std::uint8_t>(flags | FLAG_ZERO);
            }
            if ((result & 0x8000u) != 0u)
            {
                flags = static_cast<std::uint8_t>(flags | FLAG_NEGATIVE);
            }
            if (product32 > 0xFFFFu)
            {
                flags = static_cast<std::uint8_t>(flags | FLAG_CARRY | FLAG_OVERFLOW);
            }
            return flags;
        }

        [[nodiscard]] constexpr std::uint8_t compute_div_flags(
            std::uint16_t result,
            std::uint16_t remainder,
            std::uint8_t prev_flags) noexcept
        {
            std::uint8_t flags = static_cast<std::uint8_t>(prev_flags & FLAG_INTERRUPT);
            if (result == 0u)
            {
                flags = static_cast<std::uint8_t>(flags | FLAG_ZERO);
            }
            if ((result & 0x8000u) != 0u)
            {
                flags = static_cast<std::uint8_t>(flags | FLAG_NEGATIVE);
            }
            // Carry/Overflow stay clear on standard unsigned DIV unless your ISA defines otherwise;
            // keep `remainder` used so there are no unused-parameter warnings.
            if (remainder == 0u && result == 0u)
            {
                flags = static_cast<std::uint8_t>(flags | FLAG_ZERO);
            }
            return flags;
        }

        [[nodiscard]] constexpr std::uint8_t compute_shift_flags(
            std::uint16_t result,
            bool carry_out,
            bool overflow_out,
            std::uint8_t prev_flags) noexcept
        {
            std::uint8_t flags = static_cast<std::uint8_t>(prev_flags & FLAG_INTERRUPT);
            if (result == 0u)
            {
                flags = static_cast<std::uint8_t>(flags | FLAG_ZERO);
            }
            if ((result & 0x8000u) != 0u)
            {
                flags = static_cast<std::uint8_t>(flags | FLAG_NEGATIVE);
            }
            if (carry_out)
            {
                flags = static_cast<std::uint8_t>(flags | FLAG_CARRY);
            }
            if (overflow_out)
            {
                flags = static_cast<std::uint8_t>(flags | FLAG_OVERFLOW);
            }
            return flags;
        }
    } // namespace

    Cpu::Cpu(memory::Memory &memory) noexcept
    {
        mem_ = &memory;
        reset();
    }

    void Cpu::reset() noexcept
    {
        state_.r.fill(0);
        state_.pc = 0x0000;
        state_.sp = 0xEFFF;
        state_.flags = 0;
        state_.ir = 0;
        state_.cycles = 0;
        state_.halted = false;
        state_.fault = CpuFault{};
    }

    StepResult Cpu::step() noexcept
    {
        if (mem_ == nullptr)
        {
            const auto bus_fault = make_no_bus_fault(0, memory::AccessType::Read, memory::AccessWidth::Byte8);
            const CpuFault cpu_fault{
                .code = CpuFaultCode::BusError,
                .pc = state_.pc,
                .opcode = OpCode::NOP,
                .bus_fault = bus_fault,
            };
            return StepResult{
                .state = state_,
                .bus_fault = bus_fault,
                .cpu_fault = cpu_fault,
            };
        }
        return step(*mem_);
    }

    [[nodiscard]] StepResult Cpu::step(memory::Memory &mem) noexcept
    {
        if (state_.halted || state_.fault.code != CpuFaultCode::None)
        {
            return StepResult{
                .state = state_,
                .bus_fault = make_no_bus_fault(state_.pc, memory::AccessType::Read, memory::AccessWidth::Byte8),
                .cpu_fault = state_.fault,
            };
        }

        const memory::ReadResult read_instruction = mem.read16(state_.pc);

        if (!read_instruction.ok())
        {
            state_.fault = make_cpu_fault(CpuFaultCode::BusError, state_.pc, OpCode::NOP, read_instruction.fault);
            return StepResult{
                .state = state_,
                .bus_fault = read_instruction.fault,
                .cpu_fault = state_.fault,
            };
        }

        state_.ir = read_instruction.value;

        std::uint16_t next_pc = static_cast<std::uint16_t>(state_.pc + 2u);

        const DecodedInstruction inst = decode_instruction(state_.ir);

        std::uint16_t imm16 = 0;

        if (inst.mode == AddrMode::Immediate16 || inst.mode == AddrMode::MemDirect)
        {
            const memory::ReadResult read_imm = mem.read16(next_pc);
            if (!read_imm.ok())
            {
                state_.fault = make_cpu_fault(
                    CpuFaultCode::BusError,
                    state_.pc,
                    inst.op,
                    read_imm.fault);
                return StepResult{
                    .state = state_,
                    .bus_fault = read_imm.fault,
                    .cpu_fault = state_.fault,
                };
            }
            imm16 = read_imm.value;
            next_pc = static_cast<std::uint16_t>(next_pc + 2u);
        }

        switch (inst.op)
        {
        case OpCode::NOP:
        {
            state_.pc = next_pc;
            state_.cycles += instruction_cycles(inst.op, inst.mode);
            break;
        }

        case OpCode::HALT:
        {
            state_.halted = true;
            state_.pc = next_pc;
            state_.cycles += instruction_cycles(inst.op, inst.mode);
            break;
        }

        case OpCode::MOV:
        {
            std::uint16_t value = 0;
            if (!resolve_operand16(inst.mode, state_.r, inst.rs, imm16, value))
            {
                state_.fault = make_cpu_fault(CpuFaultCode::UnsupportedAddrMode, state_.pc, inst.op);
                return StepResult{
                    .state = state_,
                    .bus_fault = make_no_bus_fault(state_.pc, memory::AccessType::Read, memory::AccessWidth::Byte8),
                    .cpu_fault = state_.fault,
                };
            }
            state_.r[reg_index(inst.rd)] = value;
            state_.pc = next_pc;
            state_.cycles += instruction_cycles(inst.op, inst.mode);
            break;
        }

        case OpCode::ADD:
        {
            std::uint16_t value = 0;
            if (!resolve_operand16(inst.mode, state_.r, inst.rs, imm16, value))
            {
                state_.fault = make_cpu_fault(CpuFaultCode::UnsupportedAddrMode, state_.pc, inst.op);
                return StepResult{
                    .state = state_,
                    .bus_fault = make_no_bus_fault(state_.pc, memory::AccessType::Read, memory::AccessWidth::Byte8),
                    .cpu_fault = state_.fault,
                };
            }
            const std::uint16_t lhs = state_.r[reg_index(inst.rd)];
            const std::uint32_t sum32 = static_cast<std::uint32_t>(lhs) + static_cast<std::uint32_t>(value);
            const std::uint16_t result = static_cast<std::uint16_t>(sum32 & 0xFFFF);
            state_.r[reg_index(inst.rd)] = result;
            state_.flags = compute_add_flags(lhs, value, result, sum32, state_.flags);
            state_.pc = next_pc;
            state_.cycles += instruction_cycles(inst.op, inst.mode);
            break;
        }

        case OpCode::SUB:
        {
            std::uint16_t rhs = 0;
            if (!resolve_operand16(inst.mode, state_.r, inst.rs, imm16, rhs))
            {
                state_.fault = make_cpu_fault(CpuFaultCode::UnsupportedAddrMode, state_.pc, inst.op);
                return StepResult{
                    .state = state_,
                    .bus_fault = make_no_bus_fault(state_.pc, memory::AccessType::Read, memory::AccessWidth::Byte8),
                    .cpu_fault = state_.fault,
                };
            }
            const std::uint16_t lhs = state_.r[reg_index(inst.rd)];
            const std::uint32_t diff32 = static_cast<std::uint32_t>(lhs) - static_cast<std::uint32_t>(rhs);
            const std::uint16_t result = static_cast<std::uint16_t>(diff32);
            state_.r[reg_index(inst.rd)] = result;
            state_.flags = compute_sub_flags(lhs, rhs, result, state_.flags);
            state_.pc = next_pc;
            state_.cycles += instruction_cycles(inst.op, inst.mode);
            break;
        }

        case OpCode::ADC:
        {
            std::uint16_t rhs = 0;
            if (!resolve_operand16(inst.mode, state_.r, inst.rs, imm16, rhs))
            {
                state_.fault = CpuFault{
                    .code = CpuFaultCode::UnsupportedAddrMode,
                    .pc = state_.pc,
                    .opcode = inst.op,
                    .bus_fault = make_no_bus_fault(state_.pc, memory::AccessType::Read, memory::AccessWidth::Word16),
                };
                return StepResult{
                    .state = state_,
                    .bus_fault = make_no_bus_fault(state_.pc, memory::AccessType::Read, memory::AccessWidth::Word16),
                    .cpu_fault = state_.fault};
            }

            const std::uint32_t carry_in = ((state_.flags & FLAG_CARRY) != 0) ? 1u : 0u;
            const std::uint16_t lhs = state_.r[reg_index(inst.rd)];
            const std::uint32_t sum32 = static_cast<std::uint32_t>(lhs) + static_cast<std::uint32_t>(rhs) + carry_in;
            const std::uint16_t result = static_cast<std::uint16_t>(sum32);

            state_.r[reg_index(inst.rd)] = result;
            state_.flags = compute_adc_flags(lhs, rhs, result, sum32, state_.flags);
            state_.pc = next_pc;
            state_.cycles += instruction_cycles(inst.op, inst.mode);
            break;
        }

        case OpCode::SBB:
        {
            std::uint16_t rhs = 0;
            if (!resolve_operand16(inst.mode, state_.r, inst.rs, imm16, rhs))
            {
                state_.fault = make_cpu_fault(CpuFaultCode::UnsupportedAddrMode, state_.pc, inst.op);
                return StepResult{
                    .state = state_,
                    .bus_fault = make_no_bus_fault(state_.pc, memory::AccessType::Read, memory::AccessWidth::Word16),
                    .cpu_fault = state_.fault,
                };
            }
            const std::uint32_t borrow_in = ((state_.flags & FLAG_CARRY) != 0u) ? 1u : 0u;
            const std::uint16_t lhs = state_.r[reg_index(inst.rd)];
            const std::uint32_t diff32 =
                static_cast<std::uint32_t>(lhs) - (static_cast<std::uint32_t>(rhs) + borrow_in);
            const std::uint16_t result = static_cast<std::uint16_t>(diff32);

            state_.r[reg_index(inst.rd)] = result;
            state_.flags = compute_sbb_flags(lhs, rhs, result, borrow_in, state_.flags);
            state_.pc = next_pc;
            state_.cycles += instruction_cycles(inst.op, inst.mode);
            break;
        }

        case OpCode::INC:
        {
            if (inst.mode != AddrMode::RegOrImplicit)
            {
                state_.fault = make_cpu_fault(CpuFaultCode::UnsupportedAddrMode, state_.pc, inst.op);
                return StepResult{
                    .state = state_,
                    .bus_fault = make_no_bus_fault(state_.pc, memory::AccessType::Read, memory::AccessWidth::Word16),
                    .cpu_fault = state_.fault,
                };
            }
            const std::uint16_t lhs = state_.r[reg_index(inst.rd)];
            const std::uint16_t result = lhs + 1;
            state_.r[reg_index(inst.rd)] = result;
            state_.flags = compute_inc_flags(lhs, result, state_.flags);
            state_.pc = next_pc;
            state_.cycles += instruction_cycles(inst.op, inst.mode);
            break;
        }

        case OpCode::DEC:
        {
            if (inst.mode != AddrMode::RegOrImplicit)
            {
                state_.fault = make_cpu_fault(CpuFaultCode::UnsupportedAddrMode, state_.pc, inst.op);
                return StepResult{
                    .state = state_,
                    .bus_fault = make_no_bus_fault(state_.pc, memory::AccessType::Read, memory::AccessWidth::Word16),
                    .cpu_fault = state_.fault,
                };
            }
            const std::uint16_t lhs = state_.r[reg_index(inst.rd)];
            const std::uint16_t result = lhs - 1;
            state_.r[reg_index(inst.rd)] = result;
            state_.flags = compute_dec_flags(lhs, result, state_.flags);
            state_.pc = next_pc;
            state_.cycles += instruction_cycles(inst.op, inst.mode);
            break;
        }

        case OpCode::NEG:
        {
            if (inst.mode != AddrMode::RegOrImplicit)
            {
                state_.fault = make_cpu_fault(CpuFaultCode::UnsupportedAddrMode, state_.pc, OpCode::NEG);
                return StepResult{
                    .state = state_,
                    .bus_fault = make_no_bus_fault(state_.pc, memory::AccessType::Read, memory::AccessWidth::Byte8),
                    .cpu_fault = state_.fault,
                };
            }

            const std::uint16_t lhs = state_.r[reg_index(inst.rd)];
            const std::uint16_t result = static_cast<std::uint16_t>(0u - lhs);
            state_.r[reg_index(inst.rd)] = result;
            state_.flags = compute_neg_flags(lhs, result, state_.flags);
            state_.pc = next_pc;
            state_.cycles += instruction_cycles(inst.op, inst.mode);
            break;
        }

        case OpCode::AND:
        {
            std::uint16_t rhs = 0;
            if (!resolve_operand16(inst.mode, state_.r, inst.rs, imm16, rhs))
            {
                state_.fault = make_cpu_fault(CpuFaultCode::UnsupportedAddrMode, state_.pc, inst.op);
                return StepResult{
                    .state = state_,
                    .bus_fault = make_no_bus_fault(state_.pc, memory::AccessType::Read, memory::AccessWidth::Byte8),
                    .cpu_fault = state_.fault,
                };
            }
            const std::uint16_t result = static_cast<std::uint16_t>(state_.r[reg_index(inst.rd)] & rhs);
            state_.r[reg_index(inst.rd)] = result;
            state_.flags = compute_logic_flags(result, state_.flags);
            state_.pc = next_pc;
            state_.cycles += instruction_cycles(inst.op, inst.mode);
            break;
        }

        case OpCode::OR:
        {
            std::uint16_t rhs = 0;
            if (!resolve_operand16(inst.mode, state_.r, inst.rs, imm16, rhs))
            {
                state_.fault = make_cpu_fault(CpuFaultCode::UnsupportedAddrMode, state_.pc, inst.op);
                return StepResult{
                    .state = state_,
                    .bus_fault = make_no_bus_fault(state_.pc, memory::AccessType::Read, memory::AccessWidth::Byte8),
                    .cpu_fault = state_.fault,
                };
            }
            const std::uint16_t result = static_cast<std::uint16_t>(state_.r[reg_index(inst.rd)] | rhs);
            state_.r[reg_index(inst.rd)] = result;
            state_.flags = compute_logic_flags(result, state_.flags);
            state_.pc = next_pc;
            state_.cycles += instruction_cycles(inst.op, inst.mode);
            break;
        }

        case OpCode::XOR:
        {
            std::uint16_t rhs = 0;
            if (!resolve_operand16(inst.mode, state_.r, inst.rs, imm16, rhs))
            {
                state_.fault = make_cpu_fault(CpuFaultCode::UnsupportedAddrMode, state_.pc, inst.op);
                return StepResult{
                    .state = state_,
                    .bus_fault = make_no_bus_fault(state_.pc, memory::AccessType::Read, memory::AccessWidth::Byte8),
                    .cpu_fault = state_.fault,
                };
            }
            const std::uint16_t result = static_cast<std::uint16_t>(state_.r[reg_index(inst.rd)] ^ rhs);
            state_.r[reg_index(inst.rd)] = result;
            state_.flags = compute_logic_flags(result, state_.flags);
            state_.pc = next_pc;
            state_.cycles += instruction_cycles(inst.op, inst.mode);
            break;
        }

        case OpCode::NOT:
        {
            if (inst.mode != AddrMode::RegOrImplicit)
            {
                state_.fault = make_cpu_fault(CpuFaultCode::UnsupportedAddrMode, state_.pc, inst.op);
                return StepResult{
                    .state = state_,
                    .bus_fault = make_no_bus_fault(state_.pc, memory::AccessType::Read, memory::AccessWidth::Byte8),
                    .cpu_fault = state_.fault,
                };
            }
            const std::uint16_t result = static_cast<std::uint16_t>(~state_.r[reg_index(inst.rd)]);
            state_.r[reg_index(inst.rd)] = result;
            state_.flags = compute_not_flags(result, state_.flags);
            state_.pc = next_pc;
            state_.cycles += instruction_cycles(inst.op, inst.mode);
            break;
        }

        case OpCode::CMP:
        {
            std::uint16_t rhs = 0;
            if (!resolve_operand16(inst.mode, state_.r, inst.rs, imm16, rhs))
            {
                state_.fault = make_cpu_fault(CpuFaultCode::UnsupportedAddrMode, state_.pc,
                                              inst.op);
                return StepResult{
                    .state = state_,
                    .bus_fault = make_no_bus_fault(state_.pc, memory::AccessType::Read, memory::AccessWidth::Byte8),
                    .cpu_fault = state_.fault};
            }
            const std::uint16_t lhs = state_.r[reg_index(inst.rd)];
            const std::uint32_t diff32 = static_cast<std::uint32_t>(lhs) - static_cast<std::uint32_t>(rhs);
            const std::uint16_t result = static_cast<std::uint16_t>(diff32);
            state_.flags = compute_sub_flags(lhs, rhs, result, state_.flags);
            state_.pc = next_pc;
            state_.cycles += instruction_cycles(inst.op, inst.mode);
            break;
        }

        case OpCode::TEST:
        {
            std::uint16_t rhs = 0;
            if (!resolve_operand16(inst.mode, state_.r, inst.rs, imm16, rhs))
            {
                state_.fault = make_cpu_fault(CpuFaultCode::UnsupportedAddrMode, state_.pc, inst.op);
                return StepResult{
                    .state = state_,
                    .bus_fault = make_no_bus_fault(state_.pc, memory::AccessType::Read, memory::AccessWidth::Byte8),
                    .cpu_fault = state_.fault};
            }
            const std::uint16_t result = static_cast<std::uint16_t>(state_.r[reg_index(inst.rd)] & rhs);
            state_.flags = compute_logic_flags(result, state_.flags);
            state_.pc = next_pc;
            state_.cycles += instruction_cycles(inst.op, inst.mode);
            break;
        }

        case OpCode::JMP:
        {
            std::uint16_t target = 0;
            if (!resolve_branch_target(inst.mode, state_.r, inst.rd, imm16, target))
            {
                state_.fault = make_cpu_fault(CpuFaultCode::UnsupportedAddrMode, state_.pc, inst.op);
                return StepResult{
                    .state = state_,
                    .bus_fault = make_no_bus_fault(state_.pc, memory::AccessType::Read, memory::AccessWidth::Byte8),
                    .cpu_fault = state_.fault,
                };
            }
            state_.pc = target;
            state_.cycles += instruction_cycles(inst.op, inst.mode);
            break;
        }

        case OpCode::JZ:
        case OpCode::JNZ:
        case OpCode::JC:
        case OpCode::JNC:
        case OpCode::JN:
        case OpCode::JNN:
        case OpCode::JV:
        case OpCode::JNV:
        {
            std::uint16_t target = 0;
            if (!resolve_branch_target(inst.mode, state_.r, inst.rd, imm16, target))
            {
                state_.fault = make_cpu_fault(CpuFaultCode::UnsupportedAddrMode, state_.pc, inst.op);
                return StepResult{
                    .state = state_,
                    .bus_fault = make_no_bus_fault(state_.pc, memory::AccessType::Read, memory::AccessWidth::Byte8),
                    .cpu_fault = state_.fault,
                };
            }
            state_.pc = is_branch_taken(inst.op, state_.flags) ? target : next_pc;
            state_.cycles += instruction_cycles(inst.op, inst.mode);
            break;
        }

        case OpCode::PUSH:
        {
            std::uint16_t value = 0;
            if (!resolve_operand16(inst.mode, state_.r, inst.rs, imm16, value))
            {
                state_.fault = make_cpu_fault(CpuFaultCode::UnsupportedAddrMode, state_.pc, inst.op);
                return StepResult{
                    .state = state_,
                    .bus_fault = make_no_bus_fault(state_.pc, memory::AccessType::Read, memory::AccessWidth::Word16),
                    .cpu_fault = state_.fault,
                };
            }
            memory::BusFault bus_fault{};
            if (!push16(mem, state_.sp, value, bus_fault))
            {
                state_.fault = make_cpu_fault(CpuFaultCode::BusError, state_.pc, inst.op, bus_fault);
                return StepResult{
                    .state = state_,
                    .bus_fault = bus_fault,
                    .cpu_fault = state_.fault,
                };
            }
            state_.pc = next_pc;
            state_.cycles += instruction_cycles(inst.op, inst.mode);
            break;
        }

        case OpCode::POP:
        {
            std::uint16_t value = 0;
            if (inst.mode != AddrMode::RegOrImplicit)
            {
                state_.fault = make_cpu_fault(CpuFaultCode::UnsupportedAddrMode, state_.pc, inst.op);
                return StepResult{
                    .state = state_,
                    .bus_fault = make_no_bus_fault(state_.pc, memory::AccessType::Read, memory::AccessWidth::Word16),
                    .cpu_fault = state_.fault,
                };
            }
            memory::BusFault bus_fault{};
            if (!pop16(mem, state_.sp, value, bus_fault))
            {
                state_.fault = make_cpu_fault(CpuFaultCode::BusError, state_.pc, inst.op, bus_fault);
                return StepResult{
                    .state = state_,
                    .bus_fault = bus_fault,
                    .cpu_fault = state_.fault,
                };
            }
            state_.r[reg_index(inst.rd)] = value;
            state_.pc = next_pc;
            state_.cycles += instruction_cycles(inst.op, inst.mode);
            break;
        }

        case OpCode::CALL:
        {
            std::uint16_t target = 0;
            if (!resolve_branch_target(inst.mode, state_.r, inst.rd, imm16, target))
            {
                state_.fault = make_cpu_fault(CpuFaultCode::UnsupportedAddrMode, state_.pc, inst.op);
                return StepResult{
                    .state = state_,
                    .bus_fault = make_no_bus_fault(state_.pc, memory::AccessType::Read, memory::AccessWidth::Word16),
                    .cpu_fault = state_.fault,
                };
            }
            memory::BusFault bus_fault{};
            if (!push16(mem, state_.sp, next_pc, bus_fault))
            {
                state_.fault = make_cpu_fault(CpuFaultCode::BusError, state_.pc, inst.op, bus_fault);
                return StepResult{
                    .state = state_,
                    .bus_fault = bus_fault,
                    .cpu_fault = state_.fault,
                };
            }
            state_.pc = target;
            state_.cycles += instruction_cycles(inst.op, inst.mode);
            break;
        }

        case OpCode::RET:
        {
            if (inst.mode != AddrMode::RegOrImplicit)
            {
                state_.fault = make_cpu_fault(CpuFaultCode::UnsupportedAddrMode, state_.pc, inst.op);
                return StepResult{
                    .state = state_,
                    .bus_fault = make_no_bus_fault(state_.pc, memory::AccessType::Read,
                                                   memory::AccessWidth::Word16),
                    .cpu_fault = state_.fault,
                };
            }

            std::uint16_t return_addr = 0;
            memory::BusFault bus_fault{};
            if (!pop16(mem, state_.sp, return_addr, bus_fault))
            {
                state_.fault = make_cpu_fault(CpuFaultCode::BusError, state_.pc, inst.op,
                                              bus_fault);
                return StepResult{
                    .state = state_,
                    .bus_fault = bus_fault,
                    .cpu_fault = state_.fault,
                };
            }
            state_.pc = return_addr;
            state_.cycles += instruction_cycles(inst.op, inst.mode);
            break;
        }

        case OpCode::LOAD:
        {
            if ((inst.mode != AddrMode::MemDirect) && (inst.mode != AddrMode::MemIndirect))
            {
                state_.fault = make_cpu_fault(CpuFaultCode::UnsupportedAddrMode, state_.pc, inst.op);
                return StepResult{
                    .state = state_,
                    .bus_fault = make_no_bus_fault(state_.pc, memory::AccessType::Read, memory::AccessWidth::Word16),
                    .cpu_fault = state_.fault,
                };
            }
            std::uint16_t address = 0;
            if (inst.mode == AddrMode::MemIndirect)
            {
                address = state_.r[reg_index(inst.rs)];
            }
            else if (inst.mode == AddrMode::MemDirect)
            {
                address = imm16;
            }
            const memory::ReadResult read_result = mem.read16(address);
            if (!read_result.ok())
            {
                state_.fault = make_cpu_fault(CpuFaultCode::BusError, state_.pc, inst.op, read_result.fault);
                return StepResult{
                    .state = state_,
                    .bus_fault = read_result.fault,
                    .cpu_fault = state_.fault,
                };
            }
            state_.r[reg_index(inst.rd)] = read_result.value;
            state_.pc = next_pc;
            state_.cycles += instruction_cycles(inst.op, inst.mode);
            break;
        }

        case OpCode::LOADB:
        {
            if ((inst.mode != AddrMode::MemDirect) && (inst.mode != AddrMode::MemIndirect))
            {
                state_.fault = make_cpu_fault(CpuFaultCode::UnsupportedAddrMode, state_.pc, inst.op);
                return StepResult{
                    .state = state_,
                    .bus_fault = make_no_bus_fault(state_.pc, memory::AccessType::Read, memory::AccessWidth::Byte8),
                    .cpu_fault = state_.fault,
                };
            }
            std::uint16_t address = 0;
            if (inst.mode == AddrMode::MemDirect)
            {
                address = imm16;
            }
            else
            {
                address = state_.r[reg_index(inst.rs)];
            }
            const memory::ReadResult read_result = mem.read8(address);
            if (!read_result.ok())
            {
                state_.fault = make_cpu_fault(CpuFaultCode::BusError, state_.pc, inst.op, read_result.fault);
                return StepResult{
                    .state = state_,
                    .bus_fault = read_result.fault,
                    .cpu_fault = state_.fault,
                };
            }
            state_.r[reg_index(inst.rd)] = static_cast<std::uint16_t>(read_result.value);
            state_.pc = next_pc;
            state_.cycles += instruction_cycles(inst.op, inst.mode);
            break;
        }

        case OpCode::STORE:
        {
            if ((inst.mode != AddrMode::MemDirect) && (inst.mode != AddrMode::MemIndirect))
            {
                state_.fault = make_cpu_fault(CpuFaultCode::UnsupportedAddrMode, state_.pc, inst.op);
                return StepResult{
                    .state = state_,
                    .bus_fault = make_no_bus_fault(state_.pc, memory::AccessType::Write, memory::AccessWidth::Word16),
                    .cpu_fault = state_.fault,
                };
            }

            const std::uint16_t address = (inst.mode == AddrMode::MemIndirect)
                                              ? state_.r[reg_index(inst.rd)]
                                              : imm16;
            const std::uint16_t value = state_.r[reg_index(inst.rs)];

            const memory::BusFault write_fault = mem.write16(address, value);
            if (!write_fault.ok())
            {
                state_.fault = make_cpu_fault(CpuFaultCode::BusError, state_.pc, inst.op, write_fault);
                return StepResult{
                    .state = state_,
                    .bus_fault = write_fault,
                    .cpu_fault = state_.fault,
                };
            }

            state_.pc = next_pc;
            state_.cycles += instruction_cycles(inst.op, inst.mode);
            break;
        }

        case OpCode::STOREB:
        {
            if ((inst.mode != AddrMode::MemDirect) && (inst.mode != AddrMode::MemIndirect))
            {
                state_.fault = make_cpu_fault(CpuFaultCode::UnsupportedAddrMode, state_.pc, inst.op);
                return StepResult{
                    .state = state_,
                    .bus_fault = make_no_bus_fault(state_.pc, memory::AccessType::Write, memory::AccessWidth::Byte8),
                    .cpu_fault = state_.fault,
                };
            }

            const std::uint16_t address = (inst.mode == AddrMode::MemIndirect)
                                              ? state_.r[reg_index(inst.rd)]
                                              : imm16;
            const std::uint8_t byte_val = static_cast<std::uint8_t>(state_.r[reg_index(inst.rs)] & 0x00FFu);

            const memory::BusFault write_fault = mem.write8(address, byte_val);
            if (!write_fault.ok())
            {
                state_.fault = make_cpu_fault(CpuFaultCode::BusError, state_.pc, inst.op, write_fault);
                return StepResult{
                    .state = state_,
                    .bus_fault = write_fault,
                    .cpu_fault = state_.fault,
                };
            }

            state_.pc = next_pc;
            state_.cycles += instruction_cycles(inst.op, inst.mode);
            break;
        }
        
        case OpCode::XCHG:
        {
            if (inst.mode != AddrMode::RegOrImplicit)
            {
                state_.fault = make_cpu_fault(CpuFaultCode::UnsupportedAddrMode, state_.pc, inst.op);
                return StepResult{
                    .state = state_,
                    .bus_fault = make_no_bus_fault(state_.pc, memory::AccessType::Read, memory::AccessWidth::Word16),
                    .cpu_fault = state_.fault,
                };
            }

            const std::uint16_t rd_val = state_.r[reg_index(inst.rd)];
            const std::uint16_t rs_val = state_.r[reg_index(inst.rs)];

            state_.r[reg_index(inst.rd)] = rs_val;
            state_.r[reg_index(inst.rs)] = rd_val;

            state_.pc = next_pc;
            state_.cycles += instruction_cycles(inst.op, inst.mode);
            break;
        }

        case OpCode::MOVB:
        {
            std::uint16_t raw_src = 0;
            if (!resolve_operand16(inst.mode, state_.r, inst.rs, imm16, raw_src))
            {
                state_.fault = make_cpu_fault(CpuFaultCode::UnsupportedAddrMode, state_.pc, inst.op);
                return StepResult{
                    .state = state_,
                    .bus_fault = make_no_bus_fault(state_.pc, memory::AccessType::Read, memory::AccessWidth::Byte8),
                    .cpu_fault = state_.fault,
                };
            }

            const std::uint16_t high_byte = static_cast<std::uint16_t>(state_.r[reg_index(inst.rd)] & 0xFF00u);
            const std::uint16_t low_byte = static_cast<std::uint16_t>(raw_src & 0x00FFu);
            state_.r[reg_index(inst.rd)] = static_cast<std::uint16_t>(high_byte | low_byte);

            state_.pc = next_pc;
            state_.cycles += instruction_cycles(inst.op, inst.mode);
            break;
        }

        case OpCode::ADDB:
        {
            std::uint16_t rhs = 0;
            if (!resolve_operand16(inst.mode, state_.r, inst.rs, imm16, rhs))
            {
                state_.fault = make_cpu_fault(CpuFaultCode::UnsupportedAddrMode, state_.pc, inst.op);
                return StepResult{
                    .state = state_,
                    .bus_fault = make_no_bus_fault(state_.pc, memory::AccessType::Read, memory::AccessWidth::Byte8),
                    .cpu_fault = state_.fault,
                };
            }
            const std::uint16_t lhs = state_.r[reg_index(inst.rd)];
            const std::uint16_t sum16 =
                static_cast<std::uint16_t>(lhs & 0x00FFu) +
                static_cast<std::uint16_t>(rhs & 0x00FFu);
            const std::uint8_t result = static_cast<std::uint8_t>(sum16 & 0x00FFu);
            state_.r[reg_index(inst.rd)] = static_cast<std::uint16_t>((lhs & 0xFF00u) | result);
            state_.flags = compute_add8_flags(static_cast<std::uint8_t>(lhs & 0x00FFu), static_cast<std::uint8_t>(rhs & 0x00FFu), result, sum16, state_.flags);
            state_.pc = next_pc;
            state_.cycles += instruction_cycles(inst.op, inst.mode);
            break;
        }

        case OpCode::SUBB:
        {
            std::uint16_t rhs = 0;
            if (!resolve_operand16(inst.mode, state_.r, inst.rs, imm16, rhs))
            {
                state_.fault = make_cpu_fault(CpuFaultCode::UnsupportedAddrMode, state_.pc, inst.op);
                return StepResult{
                    .state = state_,
                    .bus_fault = make_no_bus_fault(state_.pc, memory::AccessType::Read, memory::AccessWidth::Byte8),
                    .cpu_fault = state_.fault,
                };
            }
            const std::uint16_t lhs = state_.r[reg_index(inst.rd)];
            const std::uint16_t diff16 = static_cast<std::uint16_t>(lhs) - static_cast<std::uint16_t>(rhs);
            const std::uint8_t result = static_cast<std::uint8_t>(diff16 & 0x00FFu);
            state_.r[reg_index(inst.rd)] = static_cast<std::uint16_t>((lhs & 0xFF00u) | result);
            state_.flags = compute_sub8_flags(static_cast<std::uint8_t>(lhs & 0x00FFu), static_cast<std::uint8_t>(rhs & 0x00FFu), result, state_.flags);
            state_.pc = next_pc;
            state_.cycles += instruction_cycles(inst.op, inst.mode);
            break;
        }

        case OpCode::INCB:
        {
            if (inst.mode != AddrMode::RegOrImplicit)
            {
                state_.fault = make_cpu_fault(CpuFaultCode::UnsupportedAddrMode, state_.pc, inst.op);
                return StepResult{
                    .state = state_,
                    .bus_fault = make_no_bus_fault(state_.pc, memory::AccessType::Read, memory::AccessWidth::Byte8),
                    .cpu_fault = state_.fault,
                };
            }

            const std::uint16_t prev_rd = state_.r[reg_index(inst.rd)];
            const std::uint8_t lhs8 = static_cast<std::uint8_t>(prev_rd & 0x00FFu);
            const std::uint8_t result8 = static_cast<std::uint8_t>(
                static_cast<std::uint16_t>(lhs8) + 1u);

            const std::uint16_t high_byte = static_cast<std::uint16_t>(prev_rd & 0xFF00u);
            state_.r[reg_index(inst.rd)] = static_cast<std::uint16_t>(high_byte | result8);
            state_.flags = compute_inc8_flags(lhs8, result8, state_.flags);
            state_.pc = next_pc;
            state_.cycles += instruction_cycles(inst.op, inst.mode);
            break;
        }

        case OpCode::DECB:
        {
            if (inst.mode != AddrMode::RegOrImplicit)
            {
                state_.fault = make_cpu_fault(CpuFaultCode::UnsupportedAddrMode, state_.pc, inst.op);
                return StepResult{
                    .state = state_,
                    .bus_fault = make_no_bus_fault(state_.pc, memory::AccessType::Read, memory::AccessWidth::Byte8),
                    .cpu_fault = state_.fault,
                };
            }

            const std::uint16_t prev_rd = state_.r[reg_index(inst.rd)];
            const std::uint8_t lhs8 = static_cast<std::uint8_t>(prev_rd & 0x00FFu);
            const std::uint8_t result8 = static_cast<std::uint8_t>(
                static_cast<std::uint16_t>(lhs8) - 1u);

            const std::uint16_t high_byte = static_cast<std::uint16_t>(prev_rd & 0xFF00u);
            state_.r[reg_index(inst.rd)] = static_cast<std::uint16_t>(high_byte | result8);
            state_.flags = compute_dec8_flags(lhs8, result8, state_.flags);
            state_.pc = next_pc;
            state_.cycles += instruction_cycles(inst.op, inst.mode);
            break;
        }

        case OpCode::ANDB:
        {
            std::uint16_t raw_rhs = 0;
            if (!resolve_operand16(inst.mode, state_.r, inst.rs, imm16, raw_rhs))
            {
                state_.fault = make_cpu_fault(CpuFaultCode::UnsupportedAddrMode, state_.pc, inst.op);
                return StepResult{
                    .state = state_,
                    .bus_fault = make_no_bus_fault(state_.pc, memory::AccessType::Read, memory::AccessWidth::Byte8),
                    .cpu_fault = state_.fault,
                };
            }

            const std::uint16_t prev_rd = state_.r[reg_index(inst.rd)];
            const std::uint8_t lhs8 = static_cast<std::uint8_t>(prev_rd & 0x00FFu);
            const std::uint8_t rhs8 = static_cast<std::uint8_t>(raw_rhs & 0x00FFu);
            const std::uint8_t result8 = static_cast<std::uint8_t>(lhs8 & rhs8);

            const std::uint16_t high_byte = static_cast<std::uint16_t>(prev_rd & 0xFF00u);
            state_.r[reg_index(inst.rd)] = static_cast<std::uint16_t>(high_byte | result8);
            state_.flags = compute_logic8_flags(result8, state_.flags);
            state_.pc = next_pc;
            state_.cycles += instruction_cycles(inst.op, inst.mode);
            break;
        }

        case OpCode::ORB:
        {
            std::uint16_t raw_rhs = 0;
            if (!resolve_operand16(inst.mode, state_.r, inst.rs, imm16, raw_rhs))
            {
                state_.fault = make_cpu_fault(CpuFaultCode::UnsupportedAddrMode, state_.pc, inst.op);
                return StepResult{
                    .state = state_,
                    .bus_fault = make_no_bus_fault(state_.pc, memory::AccessType::Read, memory::AccessWidth::Byte8),
                    .cpu_fault = state_.fault,
                };
            }

            const std::uint16_t prev_rd = state_.r[reg_index(inst.rd)];
            const std::uint8_t lhs8 = static_cast<std::uint8_t>(prev_rd & 0x00FFu);
            const std::uint8_t rhs8 = static_cast<std::uint8_t>(raw_rhs & 0x00FFu);
            const std::uint8_t result8 = static_cast<std::uint8_t>(lhs8 | rhs8);

            const std::uint16_t high_byte = static_cast<std::uint16_t>(prev_rd & 0xFF00u);
            state_.r[reg_index(inst.rd)] = static_cast<std::uint16_t>(high_byte | result8);
            state_.flags = compute_logic8_flags(result8, state_.flags);
            state_.pc = next_pc;
            state_.cycles += instruction_cycles(inst.op, inst.mode);
            break;
        }

        case OpCode::XORB:
        {
            std::uint16_t raw_rhs = 0;
            if (!resolve_operand16(inst.mode, state_.r, inst.rs, imm16, raw_rhs))
            {
                state_.fault = make_cpu_fault(CpuFaultCode::UnsupportedAddrMode, state_.pc, inst.op);
                return StepResult{
                    .state = state_,
                    .bus_fault = make_no_bus_fault(state_.pc, memory::AccessType::Read, memory::AccessWidth::Byte8),
                    .cpu_fault = state_.fault,
                };
            }

            const std::uint16_t prev_rd = state_.r[reg_index(inst.rd)];
            const std::uint8_t lhs8 = static_cast<std::uint8_t>(prev_rd & 0x00FFu);
            const std::uint8_t rhs8 = static_cast<std::uint8_t>(raw_rhs & 0x00FFu);
            const std::uint8_t result8 = static_cast<std::uint8_t>(lhs8 ^ rhs8);

            const std::uint16_t high_byte = static_cast<std::uint16_t>(prev_rd & 0xFF00u);
            state_.r[reg_index(inst.rd)] = static_cast<std::uint16_t>(high_byte | result8);
            state_.flags = compute_logic8_flags(result8, state_.flags);
            state_.pc = next_pc;
            state_.cycles += instruction_cycles(inst.op, inst.mode);
            break;
        }

        case OpCode::CMPB:
        {
            std::uint16_t raw_rhs = 0;
            if (!resolve_operand16(inst.mode, state_.r, inst.rs, imm16, raw_rhs))
            {
                state_.fault = make_cpu_fault(CpuFaultCode::UnsupportedAddrMode, state_.pc, inst.op);
                return StepResult{
                    .state = state_,
                    .bus_fault = make_no_bus_fault(state_.pc, memory::AccessType::Read, memory::AccessWidth::Byte8),
                    .cpu_fault = state_.fault,
                };
            }

            const std::uint8_t lhs8 = static_cast<std::uint8_t>(state_.r[reg_index(inst.rd)] & 0x00FFu);
            const std::uint8_t rhs8 = static_cast<std::uint8_t>(raw_rhs & 0x00FFu);
            const std::uint8_t result8 = static_cast<std::uint8_t>(
                static_cast<std::uint16_t>(lhs8) - static_cast<std::uint16_t>(rhs8));

            state_.flags = compute_sub8_flags(lhs8, rhs8, result8, state_.flags);
            state_.pc = next_pc;
            state_.cycles += instruction_cycles(inst.op, inst.mode);
            break;
        }

        case OpCode::TESTB:
        {
            std::uint16_t raw_rhs = 0;
            if (!resolve_operand16(inst.mode, state_.r, inst.rs, imm16, raw_rhs))
            {
                state_.fault = make_cpu_fault(CpuFaultCode::UnsupportedAddrMode, state_.pc, inst.op);
                return StepResult{
                    .state = state_,
                    .bus_fault = make_no_bus_fault(state_.pc, memory::AccessType::Read, memory::AccessWidth::Byte8),
                    .cpu_fault = state_.fault,
                };
            }

            const std::uint8_t lhs8 = static_cast<std::uint8_t>(state_.r[reg_index(inst.rd)] & 0x00FFu);
            const std::uint8_t rhs8 = static_cast<std::uint8_t>(raw_rhs & 0x00FFu);
            const std::uint8_t result8 = static_cast<std::uint8_t>(lhs8 & rhs8);

            state_.flags = compute_logic8_flags(result8, state_.flags);
            state_.pc = next_pc;
            state_.cycles += instruction_cycles(inst.op, inst.mode);
            break;
        }

        case OpCode::MUL:
        {
            std::uint16_t rhs = 0;
            if (!resolve_operand16(inst.mode, state_.r, inst.rs, imm16, rhs))
            {
                state_.fault = make_cpu_fault(CpuFaultCode::UnsupportedAddrMode, state_.pc, inst.op);
                return StepResult{
                    .state = state_,
                    .bus_fault = make_no_bus_fault(state_.pc, memory::AccessType::Read, memory::AccessWidth::Word16),
                    .cpu_fault = state_.fault,
                };
            }
            std::uint32_t lhs = state_.r[reg_index(inst.rd)];
            std::uint32_t product32 = lhs * rhs;
            std::uint16_t result = static_cast<std::uint16_t>(product32 & 0xFFFFu);
            state_.r[reg_index(inst.rd)] = static_cast<std::uint16_t>(result);
            state_.flags = compute_mul_flags(result, product32, state_.flags);
            state_.pc = next_pc;
            state_.cycles += instruction_cycles(inst.op, inst.mode);
            break;
        }

        case OpCode::DIV:
        {
            std::uint16_t rhs = 0;
            if (!resolve_operand16(inst.mode, state_.r, inst.rs, imm16, rhs))
            {
                state_.fault = make_cpu_fault(CpuFaultCode::UnsupportedAddrMode, state_.pc, inst.op);
                return StepResult{
                    .state = state_,
                    .bus_fault = make_no_bus_fault(state_.pc, memory::AccessType::Read, memory::AccessWidth::Word16),
                    .cpu_fault = state_.fault,
                };
            }
            std::uint16_t lhs = state_.r[reg_index(inst.rd)];
            if (rhs == 0)
            {
                state_.fault = make_cpu_fault(CpuFaultCode::DivideByZero, state_.pc, inst.op);
                return StepResult{
                    .state = state_,
                    .bus_fault = make_no_bus_fault(state_.pc, memory::AccessType::Read, memory::AccessWidth::Word16),
                    .cpu_fault = state_.fault,
                };
            }
            std::uint16_t quotient = static_cast<std::uint16_t>(lhs / rhs);
            std::uint16_t remainder = static_cast<std::uint16_t>(lhs % rhs);
            state_.r[reg_index(inst.rd)] = quotient;
            // Assuming the remainder is stored in a specific register or flag; adjust as needed
            // For example: state_.r[reg_index(inst.remainder_reg)] = remainder;
            state_.flags = compute_div_flags(quotient, remainder, state_.flags);
            state_.pc = next_pc;
            state_.cycles += instruction_cycles(inst.op, inst.mode);
            break;
        }

        case OpCode::MOD:
        {
            std::uint16_t rhs = 0;
            if (!resolve_operand16(inst.mode, state_.r, inst.rs, imm16, rhs))
            {
                state_.fault = make_cpu_fault(CpuFaultCode::UnsupportedAddrMode, state_.pc, inst.op);
                return StepResult{
                    .state = state_,
                    .bus_fault = make_no_bus_fault(state_.pc, memory::AccessType::Read, memory::AccessWidth::Word16),
                    .cpu_fault = state_.fault,
                };
            }

            if (rhs == 0u)
            {
                state_.fault = make_cpu_fault(CpuFaultCode::DivideByZero, state_.pc, inst.op);
                return StepResult{
                    .state = state_,
                    .bus_fault = make_no_bus_fault(state_.pc, memory::AccessType::Read, memory::AccessWidth::Word16),
                    .cpu_fault = state_.fault,
                };
            }

            const std::uint16_t lhs = state_.r[reg_index(inst.rd)];
            const std::uint16_t remainder = static_cast<std::uint16_t>(lhs % rhs);

            state_.r[reg_index(inst.rd)] = remainder;
            state_.flags = compute_logic_flags(remainder, state_.flags);
            state_.pc = next_pc;
            state_.cycles += instruction_cycles(inst.op, inst.mode);
            break;
        }

        case OpCode::SHL:
        {
            std::uint16_t raw_count = 0;
            if (!resolve_operand16(inst.mode, state_.r, inst.rs, imm16, raw_count))
            {
                state_.fault = make_cpu_fault(CpuFaultCode::UnsupportedAddrMode, state_.pc, inst.op);
                return StepResult{
                    .state = state_,
                    .bus_fault = make_no_bus_fault(state_.pc, memory::AccessType::Read, memory::AccessWidth::Word16),
                    .cpu_fault = state_.fault,
                };
            }

            const std::uint16_t lhs = state_.r[reg_index(inst.rd)];
            const std::uint8_t count = static_cast<std::uint8_t>(raw_count & 0x0Fu);
            std::uint16_t result = lhs;
            bool carry = (state_.flags & FLAG_CARRY) != 0u;
            bool overflow = false;

            if (count > 0u)
            {
                carry = ((lhs << (count - 1u)) & 0x8000u) != 0u;
                result = static_cast<std::uint16_t>(lhs << count);
                if (count == 1u)
                {
                    overflow = (((result >> 15) ^ (carry ? 1u : 0u)) != 0u);
                }
            }

            state_.r[reg_index(inst.rd)] = result;
            state_.flags = compute_shift_flags(result, carry, overflow, state_.flags);
            state_.pc = next_pc;
            state_.cycles += instruction_cycles(inst.op, inst.mode);
            break;
        }

        case OpCode::SHR:
        {
            std::uint16_t raw_count = 0;
            if (!resolve_operand16(inst.mode, state_.r, inst.rs, imm16, raw_count))
            {
                state_.fault = make_cpu_fault(CpuFaultCode::UnsupportedAddrMode, state_.pc, inst.op);
                return StepResult{
                    .state = state_,
                    .bus_fault = make_no_bus_fault(state_.pc, memory::AccessType::Read, memory::AccessWidth::Word16),
                    .cpu_fault = state_.fault,
                };
            }

            const std::uint16_t lhs = state_.r[reg_index(inst.rd)];
            const std::uint8_t count = static_cast<std::uint8_t>(raw_count & 0x0Fu);
            std::uint16_t result = lhs;
            bool carry = (state_.flags & FLAG_CARRY) != 0u;
            bool overflow = false;

            if (count > 0u)
            {
                carry = ((lhs >> (count - 1u)) & 0x0001u) != 0u;
                result = static_cast<std::uint16_t>(lhs >> count);
                if (count == 1u)
                {
                    overflow = (lhs & 0x8000u) != 0u;
                }
            }

            state_.r[reg_index(inst.rd)] = result;
            state_.flags = compute_shift_flags(result, carry, overflow, state_.flags);
            state_.pc = next_pc;
            state_.cycles += instruction_cycles(inst.op, inst.mode);
            break;
        }

        case OpCode::SAR:
        {
            std::uint16_t raw_count = 0;
            if (!resolve_operand16(inst.mode, state_.r, inst.rs, imm16, raw_count))
            {
                state_.fault = make_cpu_fault(CpuFaultCode::UnsupportedAddrMode, state_.pc, inst.op);
                return StepResult{
                    .state = state_,
                    .bus_fault = make_no_bus_fault(state_.pc, memory::AccessType::Read, memory::AccessWidth::Word16),
                    .cpu_fault = state_.fault,
                };
            }

            const std::uint16_t lhs = state_.r[reg_index(inst.rd)];
            const std::uint8_t count = static_cast<std::uint8_t>(raw_count & 0x0Fu);
            std::uint16_t result = lhs;
            bool carry = (state_.flags & FLAG_CARRY) != 0u;

            if (count > 0u)
            {
                carry = ((lhs >> (count - 1u)) & 0x0001u) != 0u;
                result = static_cast<std::uint16_t>(static_cast<std::int16_t>(lhs) >> count);
            }

            state_.r[reg_index(inst.rd)] = result;
            state_.flags = compute_shift_flags(result, carry, false, state_.flags);
            state_.pc = next_pc;
            state_.cycles += instruction_cycles(inst.op, inst.mode);
            break;
        }

        case OpCode::ROL:
        {
            std::uint16_t raw_count = 0;
            if (!resolve_operand16(inst.mode, state_.r, inst.rs, imm16, raw_count))
            {
                state_.fault = make_cpu_fault(CpuFaultCode::UnsupportedAddrMode, state_.pc, inst.op);
                return StepResult{
                    .state = state_,
                    .bus_fault = make_no_bus_fault(state_.pc, memory::AccessType::Read, memory::AccessWidth::Word16),
                    .cpu_fault = state_.fault,
                };
            }

            const std::uint16_t lhs = state_.r[reg_index(inst.rd)];
            const std::uint8_t count = static_cast<std::uint8_t>(raw_count & 0x0Fu);
            std::uint16_t result = lhs;
            bool carry = (state_.flags & FLAG_CARRY) != 0u;
            bool overflow = false;

            if (count > 0u)
            {
                result = static_cast<std::uint16_t>(
                    (lhs << count) | (lhs >> (16u - count)));
                carry = (result & 0x0001u) != 0u;
                if (count == 1u)
                {
                    overflow = (((result >> 15) ^ (carry ? 1u : 0u)) != 0u);
                }
            }

            state_.r[reg_index(inst.rd)] = result;
            state_.flags = compute_shift_flags(result, carry, overflow, state_.flags);
            state_.pc = next_pc;
            state_.cycles += instruction_cycles(inst.op, inst.mode);
            break;
        }

        case OpCode::ROR:
        {
            std::uint16_t raw_count = 0;
            if (!resolve_operand16(inst.mode, state_.r, inst.rs, imm16, raw_count))
            {
                state_.fault = make_cpu_fault(CpuFaultCode::UnsupportedAddrMode, state_.pc, inst.op);
                return StepResult{
                    .state = state_,
                    .bus_fault = make_no_bus_fault(state_.pc, memory::AccessType::Read, memory::AccessWidth::Word16),
                    .cpu_fault = state_.fault,
                };
            }

            const std::uint16_t lhs = state_.r[reg_index(inst.rd)];
            const std::uint8_t count = static_cast<std::uint8_t>(raw_count & 0x0Fu);
            std::uint16_t result = lhs;
            bool carry = (state_.flags & FLAG_CARRY) != 0u;
            bool overflow = false;

            if (count > 0u)
            {
                result = static_cast<std::uint16_t>(
                    (lhs >> count) | (lhs << (16u - count)));
                carry = (result & 0x8000u) != 0u;
                if (count == 1u)
                {
                    overflow = (((result ^ (result << 1)) & 0x8000u) != 0u);
                }
            }

            state_.r[reg_index(inst.rd)] = result;
            state_.flags = compute_shift_flags(result, carry, overflow, state_.flags);
            state_.pc = next_pc;
            state_.cycles += instruction_cycles(inst.op, inst.mode);
            break;
        }

        case OpCode::RCL:
        {
            std::uint16_t raw_count = 0;
            if (!resolve_operand16(inst.mode, state_.r, inst.rs, imm16, raw_count))
            {
                state_.fault = make_cpu_fault(CpuFaultCode::UnsupportedAddrMode, state_.pc, inst.op);
                return StepResult{
                    .state = state_,
                    .bus_fault = make_no_bus_fault(state_.pc, memory::AccessType::Read, memory::AccessWidth::Word16),
                    .cpu_fault = state_.fault,
                };
            }

            const std::uint16_t lhs = state_.r[reg_index(inst.rd)];
            const std::uint32_t carry_in = ((state_.flags & FLAG_CARRY) != 0u) ? 1u : 0u;
            const std::uint8_t rot = static_cast<std::uint8_t>(raw_count % 17u);
            std::uint16_t result = lhs;
            bool carry_out = carry_in != 0u;
            bool overflow = false;

            if (rot > 0u)
            {
                const std::uint32_t wide17 = (carry_in << 16) | static_cast<std::uint32_t>(lhs);
                const std::uint32_t rotated17 =
                    ((wide17 << rot) | (wide17 >> (17u - rot))) & 0x1FFFFu;
                result = static_cast<std::uint16_t>(rotated17 & 0xFFFFu);
                carry_out = (rotated17 & 0x10000u) != 0u;
                if (rot == 1u)
                {
                    overflow = (((result >> 15) ^ (carry_out ? 1u : 0u)) != 0u);
                }
            }

            state_.r[reg_index(inst.rd)] = result;
            state_.flags = compute_shift_flags(result, carry_out, overflow, state_.flags);
            state_.pc = next_pc;
            state_.cycles += instruction_cycles(inst.op, inst.mode);
            break;
        }

        case OpCode::RCR:
        {
            std::uint16_t raw_count = 0;
            if (!resolve_operand16(inst.mode, state_.r, inst.rs, imm16, raw_count))
            {
                state_.fault = make_cpu_fault(CpuFaultCode::UnsupportedAddrMode, state_.pc, inst.op);
                return StepResult{
                    .state = state_,
                    .bus_fault = make_no_bus_fault(state_.pc, memory::AccessType::Read, memory::AccessWidth::Word16),
                    .cpu_fault = state_.fault,
                };
            }

            const std::uint16_t lhs = state_.r[reg_index(inst.rd)];
            const std::uint32_t carry_in = ((state_.flags & FLAG_CARRY) != 0u) ? 1u : 0u;
            const std::uint8_t rot = static_cast<std::uint8_t>(raw_count % 17u);
            std::uint16_t result = lhs;
            bool carry_out = carry_in != 0u;
            bool overflow = false;

            if (rot > 0u)
            {
                const std::uint32_t wide17 = (carry_in << 16) | static_cast<std::uint32_t>(lhs);
                const std::uint32_t rotated17 =
                    ((wide17 >> rot) | (wide17 << (17u - rot))) & 0x1FFFFu;
                result = static_cast<std::uint16_t>(rotated17 & 0xFFFFu);
                carry_out = (rotated17 & 0x10000u) != 0u;
                if (rot == 1u)
                {
                    overflow = (((result ^ (result << 1)) & 0x8000u) != 0u);
                }
            }

            state_.r[reg_index(inst.rd)] = result;
            state_.flags = compute_shift_flags(result, carry_out, overflow, state_.flags);
            state_.pc = next_pc;
            state_.cycles += instruction_cycles(inst.op, inst.mode);
            break;
        }

        case OpCode::EI:
        {
            if (inst.mode != AddrMode::RegOrImplicit)
            {
                state_.fault = make_cpu_fault(CpuFaultCode::UnsupportedAddrMode, state_.pc, inst.op);
                return StepResult{
                    .state = state_,
                    .bus_fault = make_no_bus_fault(state_.pc, memory::AccessType::Read, memory::AccessWidth::Byte8),
                    .cpu_fault = state_.fault,
                };
            }
            state_.flags = static_cast<std::uint8_t>(state_.flags | FLAG_INTERRUPT);
            state_.pc = next_pc;
            state_.cycles += instruction_cycles(inst.op, inst.mode);
            break;
        }

        case OpCode::DI:
        {
            if (inst.mode != AddrMode::RegOrImplicit)
            {
                state_.fault = make_cpu_fault(CpuFaultCode::UnsupportedAddrMode, state_.pc, inst.op);
                return StepResult{
                    .state = state_,
                    .bus_fault = make_no_bus_fault(state_.pc, memory::AccessType::Read, memory::AccessWidth::Byte8),
                    .cpu_fault = state_.fault,
                };
            }
            state_.flags = static_cast<std::uint8_t>(state_.flags & ~FLAG_INTERRUPT);
            state_.pc = next_pc;
            state_.cycles += instruction_cycles(inst.op, inst.mode);
            break;
        }

        case OpCode::SWI:
        {
            std::uint16_t vector = 0;
            if (!resolve_branch_target(inst.mode, state_.r, inst.rd, imm16, vector))
            {
                state_.fault = make_cpu_fault(CpuFaultCode::UnsupportedAddrMode, state_.pc, inst.op);
                return StepResult{
                    .state = state_,
                    .bus_fault = make_no_bus_fault(state_.pc, memory::AccessType::Read, memory::AccessWidth::Byte8),
                    .cpu_fault = state_.fault,
                };
            }

            memory::BusFault bus_fault{};
            if (!push16(mem, state_.sp, next_pc, bus_fault))
            {
                state_.fault = make_cpu_fault(CpuFaultCode::BusError, state_.pc, inst.op, bus_fault);
                return StepResult{
                    .state = state_,
                    .bus_fault = bus_fault,
                    .cpu_fault = state_.fault,
                };
            }

            const std::uint16_t saved_flags = static_cast<std::uint16_t>(state_.flags);
            if (!push16(mem, state_.sp, saved_flags, bus_fault))
            {
                state_.fault = make_cpu_fault(CpuFaultCode::BusError, state_.pc, inst.op, bus_fault);
                return StepResult{
                    .state = state_,
                    .bus_fault = bus_fault,
                    .cpu_fault = state_.fault,
                };
            }

            state_.flags = static_cast<std::uint8_t>(state_.flags & ~FLAG_INTERRUPT);
            state_.pc = vector;
            state_.cycles += instruction_cycles(inst.op, inst.mode);
            break;
        }

        case OpCode::IRET:
        {
            if (inst.mode != AddrMode::RegOrImplicit)
            {
                state_.fault = make_cpu_fault(CpuFaultCode::UnsupportedAddrMode, state_.pc, inst.op);
                return StepResult{
                    .state = state_,
                    .bus_fault = make_no_bus_fault(state_.pc, memory::AccessType::Read, memory::AccessWidth::Byte8),
                    .cpu_fault = state_.fault,
                };
            }

            std::uint16_t restored_flags = 0;
            std::uint16_t return_pc = 0;
            memory::BusFault bus_fault{};

            if (!pop16(mem, state_.sp, restored_flags, bus_fault))
            {
                state_.fault = make_cpu_fault(CpuFaultCode::BusError, state_.pc, inst.op, bus_fault);
                return StepResult{
                    .state = state_,
                    .bus_fault = bus_fault,
                    .cpu_fault = state_.fault,
                };
            }

            if (!pop16(mem, state_.sp, return_pc, bus_fault))
            {
                state_.fault = make_cpu_fault(CpuFaultCode::BusError, state_.pc, inst.op, bus_fault);
                return StepResult{
                    .state = state_,
                    .bus_fault = bus_fault,
                    .cpu_fault = state_.fault,
                };
            }

            state_.flags = static_cast<std::uint8_t>(restored_flags & 0xFFu);
            state_.pc = return_pc;
            state_.cycles += instruction_cycles(inst.op, inst.mode);
            break;
        }

        default:
            state_.fault = make_cpu_fault(CpuFaultCode::IllegalOpcode, state_.pc, inst.op);
            return StepResult{
                .state = state_,
                .bus_fault = make_no_bus_fault(state_.pc, memory::AccessType::Read, memory::AccessWidth::Byte8),
                .cpu_fault = state_.fault,
            };
        }

        return StepResult{
            .state = state_,
            .bus_fault = make_no_bus_fault(state_.pc, memory::AccessType::Read, memory::AccessWidth::Byte8),
            .cpu_fault = CpuFault{},
        };
    }

} // namespace aether::cpu