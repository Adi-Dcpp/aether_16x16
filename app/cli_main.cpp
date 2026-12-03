#include "aether/cpu.hpp"
#include "aether/memory.hpp"
#include <iostream>

int main() {
    aether::cpu::CpuState cpu{};
    aether::memory::Memory mem{};
    const auto fault = mem.write8(0x8000, 0x42);

    std::cout << "AETHER-16 CLI ready | PC=0x" << std::hex << cpu.pc
              << " | write_ok=" << fault.ok() << "\n";
    return 0;
}