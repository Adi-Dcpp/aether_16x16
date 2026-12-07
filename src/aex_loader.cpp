#include "aether/aex.hpp"
#include <fstream>
#include <limits>
#include <cstdint>
#include <cstddef>

namespace aether::aex
{
    namespace
    {
        [[nodiscard]] constexpr std::array<std::uint8_t, 2> write_u16_le(std::uint16_t value) noexcept
        {
            return {static_cast<std::uint8_t>(value & 0xFF), static_cast<std::uint8_t>((value >> 8) & 0xFF)};
        }

        [[nodiscard]] constexpr std::array<std::uint8_t, 4> write_u32_le(std::uint32_t value) noexcept
        {
            return {static_cast<std::uint8_t>(value & 0xFF),
                    static_cast<std::uint8_t>((value >> 8) & 0xFF),
                    static_cast<std::uint8_t>((value >> 16) & 0xFF),
                    static_cast<std::uint8_t>((value >> 24) & 0xFF)};
        }

        [[nodiscard]] constexpr std::uint16_t read_u16_le(const std::uint8_t *data) noexcept
        {
            return static_cast<std::uint16_t>(data[0]) | (static_cast<std::uint16_t>(data[1]) << 8);
        }

        [[nodiscard]] constexpr std::uint32_t read_u32_le(const std::uint8_t *data) noexcept
        {
            return static_cast<std::uint32_t>(data[0]) |
                   (static_cast<std::uint32_t>(data[1]) << 8) |
                   (static_cast<std::uint32_t>(data[2]) << 16) |
                   (static_cast<std::uint32_t>(data[3]) << 24);
        }

        [[nodiscard]] aex::BuildImageResult make_build_error(AexErrorCode code) noexcept
        {
            switch (code)
            {
            case AexErrorCode::None:
                return BuildImageResult{.error_code = AexErrorCode::None, .error = ""};
            case AexErrorCode::IoError:
                return BuildImageResult{.error_code = AexErrorCode::IoError, .error = "I/O error occurred."};
            case AexErrorCode::TruncatedHeader:
                return BuildImageResult{.error_code = AexErrorCode::TruncatedHeader, .error = "Header is truncated."};
            case AexErrorCode::InvalidMagic:
                return BuildImageResult{.error_code = AexErrorCode::InvalidMagic, .error = "Invalid magic number."};
            case AexErrorCode::UnsupportedFormatVersion:
                return BuildImageResult{.error_code = AexErrorCode::UnsupportedFormatVersion, .error = "Unsupported format version."};
            case AexErrorCode::UnsupportedIsaVersion:
                return BuildImageResult{.error_code = AexErrorCode::UnsupportedIsaVersion, .error = "Unsupported ISA version."};
            case AexErrorCode::EmptyPayload:
                return BuildImageResult{.error_code = AexErrorCode::EmptyPayload, .error = "Payload is empty."};
            case AexErrorCode::SizeMismatch:
                return BuildImageResult{.error_code = AexErrorCode::SizeMismatch, .error = "Size mismatch between header and payload."};
            case AexErrorCode::OutOfMemoryBounds:
                return BuildImageResult{.error_code = AexErrorCode::OutOfMemoryBounds, .error = "Load address is out of memory bounds."};
            case AexErrorCode::MemoryLoadFailed:
                return BuildImageResult{.error_code = AexErrorCode::MemoryLoadFailed, .error = "Failed to load code into memory."};
            default:
                return BuildImageResult{.error_code = code, .error = "Unknown error code."};
            }
        }

        [[nodiscard]] aex::LoadResult make_load_error(AexErrorCode code) noexcept
        {
            switch (code)
            {
            case AexErrorCode::None:
                return LoadResult{.error_code = AexErrorCode::None, .error = ""};
            case AexErrorCode::IoError:
                return LoadResult{.error_code = AexErrorCode::IoError, .error = "I/O error occurred."};
            case AexErrorCode::TruncatedHeader:
                return LoadResult{.error_code = AexErrorCode::TruncatedHeader, .error = "Header is truncated."};
            case AexErrorCode::InvalidMagic:
                return LoadResult{.error_code = AexErrorCode::InvalidMagic, .error = "Invalid magic number."};
            case AexErrorCode::UnsupportedFormatVersion:
                return LoadResult{.error_code = AexErrorCode::UnsupportedFormatVersion, .error = "Unsupported format version."};
            case AexErrorCode::UnsupportedIsaVersion:
                return LoadResult{.error_code = AexErrorCode::UnsupportedIsaVersion, .error = "Unsupported ISA version."};
            case AexErrorCode::EmptyPayload:
                return LoadResult{.error_code = AexErrorCode::EmptyPayload, .error = "Payload is empty."};
            case AexErrorCode::SizeMismatch:
                return LoadResult{.error_code = AexErrorCode::SizeMismatch, .error = "Size mismatch between header and payload."};
            case AexErrorCode::OutOfMemoryBounds:
                return LoadResult{.error_code = AexErrorCode::OutOfMemoryBounds, .error = "Load address is out of memory bounds."};
            case AexErrorCode::MemoryLoadFailed:
                return LoadResult{.error_code = AexErrorCode::MemoryLoadFailed, .error = "Failed to load code into memory."};
            default:
                return LoadResult{.error_code = code, .error = "Unknown error code."};
            }
        }
    } // namespace

    [[nodiscard]] BuildImageResult build_aex_image(
        const std::uint8_t *code,
        std::size_t code_size,
        std::uint16_t load_address ,
        std::uint16_t entry_point ,
        std::uint16_t isa_version ) noexcept
    {
        if (code_size == 0)
        {
            return make_build_error(AexErrorCode::EmptyPayload);
        }
        if (code == nullptr)
        {
            return make_build_error(AexErrorCode::IoError);
        }
        if (code_size > std::numeric_limits<std::uint32_t>::max())
        {
            return make_build_error(AexErrorCode::SizeMismatch);
        }
        constexpr std::size_t kLoadLimit = memory::kFlashSize; // or memory::kMemorySize if loading into RAM/full space
        const std::size_t addr = static_cast<std::size_t>(load_address);

        if (addr >= kLoadLimit || code_size > kLoadLimit - addr)
        {
            return make_build_error(AexErrorCode::OutOfMemoryBounds);
        }

        Header header{};
        header.magic = kMagic;
        header.format_version = kFormatVersion;
        header.isa_version = isa_version;
        header.entry_point = entry_point;
        header.load_address = load_address;
        header.code_size = static_cast<std::uint32_t>(code_size);

        std::vector<std::uint8_t> image;
        image.reserve(kHeaderSize + code_size);
        image.insert(image.end(), header.magic.begin(), header.magic.end());
        auto format_version_bytes = write_u16_le(header.format_version);
        image.insert(image.end(), format_version_bytes.begin(), format_version_bytes.end());
        auto isa_version_bytes = write_u16_le(header.isa_version);
        image.insert(image.end(), isa_version_bytes.begin(), isa_version_bytes.end());
        auto entry_point_bytes = write_u16_le(header.entry_point);
        image.insert(image.end(), entry_point_bytes.begin(), entry_point_bytes.end());
        auto load_address_bytes = write_u16_le(header.load_address);
        image.insert(image.end(), load_address_bytes.begin(), load_address_bytes.end());
        auto code_size_bytes = write_u32_le(header.code_size);
        image.insert(image.end(), code_size_bytes.begin(), code_size_bytes.end());
        image.insert(image.end(), code, code + code_size);
        BuildImageResult result{};
        result.bytes.assign(image.begin(), image.end());
        result.header = header;
        return result;
    }

    [[nodiscard]] bool write_aex_file(
        const std::string &path,
        const std::uint8_t *image,
        std::size_t image_size,
        std::string &out_error) noexcept
    {
        if (image == nullptr || image_size == 0)
        {
            out_error = "Image data is null or empty.";
            return false;
        }
        if (image_size > std::numeric_limits<std::streamsize>::max())
        {
            out_error = "Image size exceeds maximum stream size.";
            return false;
        }

        std::ofstream out(path, std::ios::binary | std::ios::trunc);
        if (!out.is_open())
        {
            out_error = "Failed to open file for writing: " + path;
            return false;
        }
        out.write(reinterpret_cast<const char *>(image), static_cast<std::streamsize>(image_size));
        if (!out.good())
        {
            out_error = "Failed to write image data to file: " + path;
            return false;
        }
        out.close();
        return true;
    }

    [[nodiscard]] LoadResult load_aex_bytes(
        const std::uint8_t *file_bytes,
        std::size_t file_size,
        memory::Memory &mem) noexcept
    {
        if (file_bytes == nullptr || file_size == 0)
        {
            return make_load_error(AexErrorCode::IoError);
        }
        if (file_size < kHeaderSize)
        {
            return make_load_error(AexErrorCode::TruncatedHeader);
        }

        Header parsed{};
        parsed.magic = {static_cast<char>(file_bytes[0]), static_cast<char>(file_bytes[1]), static_cast<char>(file_bytes[2]), static_cast<char>(file_bytes[3])};
        parsed.format_version = read_u16_le(file_bytes + 4);
        parsed.isa_version = read_u16_le(file_bytes + 6);
        parsed.entry_point = read_u16_le(file_bytes + 8);
        parsed.load_address = read_u16_le(file_bytes + 10);
        parsed.code_size = read_u32_le(file_bytes + 12);

        if (parsed.magic != kMagic)
        {
            return make_load_error(AexErrorCode::InvalidMagic);
        }
        if (parsed.format_version != kFormatVersion)
        {
            return make_load_error(AexErrorCode::UnsupportedFormatVersion);
        }
        if (parsed.isa_version != aether::kIsaVersion)
        {
            return make_load_error(AexErrorCode::UnsupportedIsaVersion);
        }
        if (parsed.code_size == 0)
        {
            return make_load_error(AexErrorCode::EmptyPayload);
        }
        if (file_size != kHeaderSize + parsed.code_size)
        {
            return make_load_error(AexErrorCode::SizeMismatch);
        }
        if (static_cast<std::size_t>(parsed.code_size) > memory::kMemorySize - static_cast<std::size_t>(parsed.load_address))
        {
            return make_load_error(AexErrorCode::OutOfMemoryBounds);
        }
        if (!mem.load_bytes(parsed.load_address, file_bytes + kHeaderSize, parsed.code_size))
        {
            return make_load_error(AexErrorCode::MemoryLoadFailed);
        }
        return LoadResult{.header = parsed, .error_code = AexErrorCode::None, .error = ""};
    }

    [[nodiscard]] LoadResult load_aex_file(
        const std::string &path,
        memory::Memory &mem) noexcept
    {
        std::ifstream in(path, std::ios::binary | std::ios::ate);
        if (!in.is_open())
        {
            return make_load_error(AexErrorCode::IoError);
        }
        const std::streamoff raw_size = in.tellg();
        if (raw_size < 0)
        {
            return make_load_error(AexErrorCode::IoError);
        }
        const std::size_t file_size = static_cast<std::size_t>(raw_size);
        if (file_size < kHeaderSize)
        {
            return make_load_error(AexErrorCode::TruncatedHeader);
        }
        // Avoid huge allocations on malformed/oversized files before byte validation
        constexpr std::size_t kMaxReasonableAexSize = kHeaderSize + memory::kMemorySize;
        if (file_size > kMaxReasonableAexSize)
        {
            return make_load_error(AexErrorCode::SizeMismatch);
        }
        in.seekg(0, std::ios::beg);
        if (!in.good())
        {
            return make_load_error(AexErrorCode::IoError);
        }
        std::vector<std::uint8_t> buffer(file_size);
        if (!in.read(reinterpret_cast<char *>(buffer.data()), raw_size))
        {
            return make_load_error(AexErrorCode::IoError);
        }
        return load_aex_bytes(buffer.data(), buffer.size(), mem);
    }

} // namespace aether::aex