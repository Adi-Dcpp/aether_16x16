#include "aether/cpu.hpp"
#include "aether/memory.hpp"
#include <iostream>

int main() {
    aether::CpuState cpu{};
    aether::Memory mem{};
    mem.write8(0x8000, 0x42);
    std::cout << "AETHER-16 CLI ready | PC=0x" << std::hex << cpu.pc
              << " | RAM[0x8000]=0x" << static_cast<int>(mem.read8(0x8000)) << "\n";
    return 0;
}
