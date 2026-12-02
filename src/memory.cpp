#include "aether/memory.hpp"

namespace aether {

std::uint8_t Memory::read8(std::uint16_t addr) const {
    return bytes_[addr];
}

void Memory::write8(std::uint16_t addr, std::uint8_t value) {
    if (addr < 0x8000) {
        return; // Flash region writes rejected in normal execution
    }
    bytes_[addr] = value;
}

} // namespace aether
