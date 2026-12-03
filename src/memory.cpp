#include "aether/memory.hpp"
#include <algorithm> // std::copy

namespace aether::memory
{

    void Memory::reset() noexcept
    {
        bytes_.fill(0);
    }

    ReadResult Memory::read8(std::uint16_t addr) const noexcept
    {
        return ReadResult{bytes_[addr], BusFault{}};
    }

    ReadResult Memory::read16(std::uint16_t addr) const noexcept
    {
        if (addr >= kMemorySize - 1)
        {
            return ReadResult{0, BusFault{BusFaultCode::AddressWraparound, addr, AccessType::Read, AccessWidth::Word16}};
        }
        if (region_of(addr) != region_of(static_cast<std::uint16_t>(addr + 1)))
        {
            return ReadResult{0, BusFault{BusFaultCode::RegionStraddle, addr, AccessType::Read, AccessWidth::Word16}};
        }
        return ReadResult{static_cast<std::uint16_t>(bytes_[addr] | (bytes_[addr + 1] << 0x08)), BusFault{}};
    }

    BusFault Memory::write8(std::uint16_t addr, std::uint8_t value) noexcept
    {
        if (region_of(addr) == MemoryRegion::Flash)
        {
            return BusFault{BusFaultCode::WriteToReadOnly, addr, AccessType::Write, AccessWidth::Byte8};
        }
        bytes_[addr] = value;
        return BusFault{};
    }

    BusFault Memory::write16(std::uint16_t addr, std::uint16_t value) noexcept
    {
        if (region_of(addr) == MemoryRegion::Flash)
        {
            return BusFault{BusFaultCode::WriteToReadOnly, addr, AccessType::Write, AccessWidth::Word16};
        }
        if (region_of(addr) != region_of(static_cast<std::uint16_t>(addr + 1)))
        {
            return BusFault{BusFaultCode::RegionStraddle, addr, AccessType::Write, AccessWidth::Word16};
        }
        bytes_[addr] = static_cast<std::uint16_t>(value & 0x00FF);
        bytes_[addr + 1] = static_cast<std::uint16_t>((value & 0xFF00) >> 0x08);
        return BusFault{};
    }

    bool Memory::load_bytes(std::uint16_t start_addr, const std::uint8_t *data, std::size_t size) noexcept
    {
        if (size == 0)
        {
            return true;
        }
        if (data == nullptr)
        {
            return false;
        }
        const std::size_t start = static_cast<std::size_t>(start_addr);
        if (size > kMemorySize - start)
        {
            return false;
        }
        for (std::size_t i = 0; i < size; ++i)
        {
            bytes_[start + i] = data[i];
        }
        return true;
    }

} // namespace aether::memory
