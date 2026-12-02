#pragma once
#include <array>
#include <cstdint>

namespace aether {

struct CpuState {
    std::array<std::uint16_t, 16> r{};
    std::uint16_t pc = 0x0000;
    std::uint16_t sp = 0xEFFF;
    std::uint8_t flags = 0;
    std::uint64_t cycles = 0;
    bool halted = false;
};

enum OpCode : std::uint8_t {
    
};

} // namespace aether
