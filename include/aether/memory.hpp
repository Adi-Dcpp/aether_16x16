#pragma once
#include <array>
#include <cstddef>
#include <cstdint>

namespace aether {

class Memory {
public:
    static constexpr std::size_t kSize = 65536;
    std::uint8_t read8(std::uint16_t addr) const;
    void write8(std::uint16_t addr, std::uint8_t value);

private:
    std::array<std::uint8_t, kSize> bytes_{};
};

} // namespace aether
