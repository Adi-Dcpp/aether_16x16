#pragma once

#include "aether/isa.hpp"
#include "aether/memory.hpp"
#include <array>
#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

namespace aether::aex
{

    inline constexpr std::array<char, 4> kMagic = {'A', 'E', 'X', '1'};
    inline constexpr std::uint16_t kFormatVersion = 0x0001;
    inline constexpr std::size_t kHeaderSize = 16;

    enum class AexErrorCode : std::uint8_t
    {
        None = 0,
        IoError,
        TruncatedHeader,
        InvalidMagic,
        UnsupportedFormatVersion,
        UnsupportedIsaVersion,
        EmptyPayload,
        SizeMismatch,
        OutOfMemoryBounds,
        MemoryLoadFailed
    };

    struct Header
    {
        std::array<char, 4> magic = kMagic;
        std::uint16_t format_version = kFormatVersion;
        std::uint16_t isa_version = aether::kIsaVersion;
        std::uint16_t entry_point = memory::kFlashStart;
        std::uint16_t load_address = memory::kFlashStart;
        std::uint32_t code_size = 0;
    };

    struct BuildImageResult
    {
        Header header{};
        std::vector<std::uint8_t> bytes{};
        AexErrorCode error_code = AexErrorCode::None;
        std::string error{};

        [[nodiscard]] constexpr bool ok() const noexcept
        {
            return error_code == AexErrorCode::None;
        }
    };

    struct LoadResult
    {
        Header header{};
        AexErrorCode error_code = AexErrorCode::None;
        std::string error{};

        [[nodiscard]] constexpr bool ok() const noexcept
        {
            return error_code == AexErrorCode::None;
        }
    };

    [[nodiscard]] BuildImageResult build_aex_image(
        const std::uint8_t *code,
        std::size_t code_size,
        std::uint16_t load_address = memory::kFlashStart,
        std::uint16_t entry_point = memory::kFlashStart,
        std::uint16_t isa_version = aether::kIsaVersion) noexcept;

    [[nodiscard]] bool write_aex_file(
        const std::string &path,
        const std::uint8_t *image,
        std::size_t image_size,
        std::string &out_error) noexcept;

    [[nodiscard]] LoadResult load_aex_bytes(
        const std::uint8_t *file_bytes,
        std::size_t file_size,
        memory::Memory &mem) noexcept;

    [[nodiscard]] LoadResult load_aex_file(
        const std::string &path,
        memory::Memory &mem) noexcept;

} // namespace aether::aex