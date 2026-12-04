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
            switch (op) {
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
        // TODO: Implement the actual CPU step logic
        return StepResult{
            .state = state_,
            .bus_fault = make_no_bus_fault(state_.pc, memory::AccessType::Read, memory::AccessWidth::Byte8),
            .cpu_fault = CpuFault{},
        };
    }

} // namespace aether::cpu