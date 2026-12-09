#pragma once
#include "aex.hpp"
#include "isa.hpp"
#include "memory.hpp"
#include <cstddef>
#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

namespace aether::asmbl
{

    struct Diagnostic
    {
        std::string file{};
        std::size_t line = 0;
        std::size_t column = 0;
        std::string message{};
    };

    struct AssembleOptions
    {
        std::uint16_t load_address = memory::kFlashStart;
        std::uint16_t entry_point = memory::kFlashStart;
        std::uint16_t isa_version = aether::kIsaVersion;
    };

    struct AssembleResult
    {
        std::vector<std::uint8_t> code{};
        aex::BuildImageResult aex_image{};
        std::vector<Diagnostic> diagnostics{};

        [[nodiscard]] constexpr bool has_errors() const noexcept
        {
            if (!diagnostics.empty() || !aex_image.ok())
            {
                return true;
            }
            return false;
        }

        [[nodiscard]] constexpr bool ok() const noexcept
        {
            return !has_errors();
        }
    };

    [[nodiscard]] AssembleResult assemble_source(
        std::string_view source,
        std::string_view file_name = "<input>",
        const AssembleOptions &options = AssembleOptions{});

    [[nodiscard]] AssembleResult assemble_file(
        std::string_view file_path,
        const AssembleOptions &options = AssembleOptions{});

} // namespace aether::asmbl