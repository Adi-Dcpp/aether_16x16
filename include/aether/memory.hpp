#pragma once

#include <cstdint>
#include <cstddef>
#include <array>
#include <span> //access an existing array, vector, or other contiguous memory without copying or owning that data.

namespace aether::memory
{
    inline constexpr std::size_t kMemorySize = 0x10000;

    // Flash: 0x0000 - 0x7FFF
    inline constexpr std::uint16_t kFlashStart = 0x0000;
    inline constexpr std::uint16_t kFlashEnd = 0x7FFF;

    inline constexpr std::size_t kFlashSize =
        static_cast<std::size_t>(kFlashEnd) - kFlashStart + 1;

    // RAM: 0x8000 - 0xEFFF
    inline constexpr std::uint16_t kRamStart = 0x8000;
    inline constexpr std::uint16_t kRamEnd = 0xEFFF;

    inline constexpr std::size_t kRamSize =
        static_cast<std::size_t>(kRamEnd) - kRamStart + 1;

    // MMIO: 0xF000 - 0xFFFF
    inline constexpr std::uint16_t kIoStart = 0xF000;
    inline constexpr std::uint16_t kIoEnd = 0xFFFF;

    inline constexpr std::size_t kIoSize =
        static_cast<std::size_t>(kIoEnd) - kIoStart + 1;

    // Compile-time validation
    static_assert(kFlashSize == 32768);
    static_assert(kRamSize == 28672);
    static_assert(kIoSize == 4096);

    static_assert(kFlashSize + kRamSize + kIoSize == kMemorySize);
    enum class AccessType : std::uint8_t
    {
        Read,
        Write
    };

    enum class AccessWidth : std::uint8_t
    {
        Byte8 = 1,
        Word16 = 2
    };

    enum class MemoryRegion : std::uint8_t
    {
        Flash,
        RAM,
        MMIO
    };

    enum class BusFaultCode : std::uint8_t
    {
        None = 0,
        AddressWraparound,
        RegionStraddle,
        WriteToReadOnly
    };

    struct BusFault
    {
        BusFaultCode code = BusFaultCode::None;
        std::uint16_t address = 0;
        AccessType access = AccessType::Read;
        AccessWidth width = AccessWidth::Byte8;

        [[nodiscard]] constexpr bool ok() const noexcept
        {
            return code == BusFaultCode::None;
        }
    };

    struct ReadResult
    {
        std::uint16_t value = 0;
        BusFault fault{};
        [[nodiscard]] constexpr bool ok() const noexcept
        {
            return fault.ok();
        }
    };

    class Memory
    {
    public:
        Memory() = default;

        void reset() noexcept;

        [[nodiscard]] constexpr MemoryRegion region_of(std::uint16_t addr) const noexcept
        {
            if (addr <= kFlashEnd)
                return MemoryRegion::Flash;
            if (addr >= kRamStart && addr <= kRamEnd)
                return MemoryRegion::RAM;
            return MemoryRegion::MMIO;
        }

        // normal runtime byte & little - endian memory access
        [[nodiscard]] ReadResult read8(std::uint16_t addr) const noexcept;
        [[nodiscard]] ReadResult read16(std::uint16_t addr) const noexcept;

        [[nodiscard]] BusFault write8(std::uint16_t addr, std::uint8_t value) noexcept;
        [[nodiscard]] BusFault write16(std::uint16_t addr, std::uint16_t value) noexcept;

        [[nodiscard]] bool load_bytes(std::uint16_t start_addr, std::span<const std::uint8_t> data) noexcept;

    private:
        std::array<std::uint8_t, kMemorySize> bytes_{};
    };
}
