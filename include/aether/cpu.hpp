#pragma once

#include "isa.hpp"
#include "memory.hpp"
#include <array>
#include <cstdint>

namespace aether::cpu
{

    enum class CpuFaultCode : std::uint8_t
    {
        None = 0,
        IllegalOpcode,
        UnsupportedAddrMode,
        DivideByZero,
        BusError
    };

    struct CpuFault
    {
        CpuFaultCode code = CpuFaultCode::None;
        std::uint16_t pc = 0x0000;
        OpCode opcode = OpCode::NOP;
        memory::BusFault bus_fault{};

        [[nodiscard]] constexpr bool ok() const noexcept
        {
            return code == CpuFaultCode::None;
        }
    };

    struct CpuState
    {
        std::array<std::uint16_t, 16> r{};
        std::uint16_t pc = 0x0000;
        std::uint16_t sp = 0xEFFF;
        std::uint8_t flags = 0;
        std::uint16_t ir = 0;
        std::uint64_t cycles = 0;
        bool halted = false;
        CpuFault fault{};
    };

    struct StepResult
    {
        CpuState state{};
        memory::BusFault bus_fault{};
        CpuFault cpu_fault{};

        [[nodiscard]] constexpr bool ok() const noexcept
        {
            return bus_fault.ok() && cpu_fault.ok();
        }

        [[nodiscard]] constexpr bool halted() const noexcept
        {
            return state.halted;
        }

        [[nodiscard]] constexpr std::uint64_t cycles() const noexcept
        {
            return state.cycles;
        }
    };

    class Cpu
    {
    public:
        Cpu() = default;
        explicit Cpu(memory::Memory &memory) noexcept;

        void reset() noexcept;

        [[nodiscard]] StepResult step(memory::Memory &mem) noexcept;
        [[nodiscard]] StepResult step() noexcept;

        [[nodiscard]] const CpuState &state() const noexcept { return state_; }
        [[nodiscard]] CpuState &state() noexcept { return state_; }

        [[nodiscard]] bool has_bound_memory() const noexcept { return mem_ != nullptr; }

    private:
        CpuState state_{};
        memory::Memory *mem_ = nullptr;
    };

} // namespace aether::cpu