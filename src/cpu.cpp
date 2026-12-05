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
                return 1u;
            case OpCode::MOV:
            case OpCode::ADD:
                return (mode == AddrMode::Immediate16) ? 2u : 1u;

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
            std::uint8_t flags = static_cast<std::uint8_t>(prev_flags | FLAG_INTERRUPT);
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
            std::uint8_t flags = static_cast<std::uint8_t>(prev_flags & FLAG_INTERRUPT);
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
            std::uint8_t flags = static_cast<std::uint8_t>(prev_flags | FLAG_INTERRUPT);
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
            std::uint8_t flags = static_cast<std::uint8_t>(prev_flags & (FLAG_INTERRUPT | FLAG_CARRY | FLAG_OVERFLOW));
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
            state_.flags = compute_sbb_flags(lhs, rhs, borrow_in, result, state_.flags);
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
            std::uint16_t rhs = 0;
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
                    .cpu_fault = state_.fault
                };
            }
            const std::uint16_t lhs = state_.r[reg_index(inst.rd)];
            const std::uint32_t diff32 = static_cast<std::uint16_t>(lhs) - static_cast<std::uint16_t>(rhs);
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
                    .cpu_fault = state_.fault
                };
            }
            const std::uint16_t result = static_cast<std::uint16_t>(state_.r[reg_index(inst.rd)] & rhs);
            state_.flags = compute_logic_flags(result, state_.flags);
            state_.pc = next_pc;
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
