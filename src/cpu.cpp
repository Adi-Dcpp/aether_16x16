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
            case OpCode::NOP:
            case OpCode::HALT:
            case OpCode::INC:
            case OpCode::DEC:
            case OpCode::NEG:
            case OpCode::NOT:
                return 1u;
            case OpCode::MOV:
            case OpCode::ADD:
            case OpCode::ADC:
            case OpCode::SUB:
            case OpCode::SBB:
            case OpCode::AND:
            case OpCode::OR:
            case OpCode::XOR:
            case OpCode::CMP:
            case OpCode::TEST:
                return (mode == AddrMode::Immediate16) ? 2u : 1u;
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
            case OpCode::PUSH:
            case OpCode::POP:
                return (mode == AddrMode::Immediate16) ? 3u : 2u;
            case OpCode::CALL:
                return (mode == AddrMode::Immediate16) ? 4u : 3u;
            case OpCode::RET:
                return (mode == AddrMode::Immediate16) ? 1u : 3u;
            default:
                return 1u; // Default cycle count for unimplemented instructions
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
            Reg rs,
            std::uint16_t imm16,
            std::uint16_t &out_target) noexcept
        {
            switch (mode)
            {
            case AddrMode::RegOrImplicit:
                out_target = regs[reg_index(rs)];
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

        [[nodiscard]] constexpr bool push16(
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

        [[nodiscard]] constexpr bool pop16(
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
                .cpu_fault = CpuFault{},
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

        if (inst.mode == AddrMode::Immediate16)
        {
            const memory::ReadResult read_imm16 = mem.read16(next_pc);
            if (!read_imm16.ok())
            {
                state_.fault = make_cpu_fault(CpuFaultCode::BusError, next_pc, inst.op, read_imm16.fault);
                return StepResult{
                    .state = state_,
                    .bus_fault = read_imm16.fault,
                    .cpu_fault = state_.fault,
                };
            }
            imm16 = read_imm16.value;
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
            if (!resolve_branch_target(inst.mode, state_.r, inst.rs, imm16, target))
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
            if (!resolve_branch_target(inst.mode, state_.r, inst.rs, imm16, target))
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
            if (!resolve_branch_target(inst.mode, state_.r, inst.rs, imm16, target))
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
