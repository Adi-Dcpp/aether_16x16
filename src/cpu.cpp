#include "aether/cpu.hpp"

#include <algorithm>
#include <cstdint>
#include <utility>

namespace aether::cpu
{
    namespace
    {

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

    } // namespace

    Cpu::Cpu(memory::Memory &memory)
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

    StepResult Cpu::step(memory::Memory &mem) noexcept{
        cpu::CpuState& state_ = Cpu::state();
        if(state_.halted || state_.fault.code != CpuFaultCode::None){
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