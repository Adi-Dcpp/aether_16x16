#include "aether/aex.hpp"
#include "aether/assembler.hpp"
#include "aether/cpu.hpp"
#include "aether/isa.hpp"
#include "aether/memory.hpp"

#include <algorithm>
#include <cctype>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <iomanip>
#include <iostream>
#include <string>
#include <string_view>

namespace
{
    [[nodiscard]] std::string to_lower_ext(const std::filesystem::path &path)
    {
        std::string ext = path.extension().string();
        for (char &ch : ext)
        {
            ch = static_cast<char>(std::tolower(static_cast<unsigned char>(ch)));
        }
        return ext;
    }

    void print_diagnostics(const std::vector<aether::asmbl::Diagnostic> &diags)
    {
        for (const auto &d : diags)
        {
            std::cerr << d.file << ":" << d.line << ":" << d.column
                      << ": error: " << d.message << "\n";
        }
    }

    void print_cpu_state(const aether::cpu::CpuState &st)
    {
        std::cout << "PC     = 0x" << std::hex << std::uppercase
                  << std::setw(4) << std::setfill('0') << st.pc << "\n"
                  << "SP     = 0x" << std::hex << std::uppercase
                  << std::setw(4) << std::setfill('0') << st.sp << "\n"
                  << "FLAGS  = 0x" << std::hex << std::uppercase
                  << std::setw(2) << std::setfill('0')
                  << static_cast<unsigned>(st.flags) << "\n"
                  << std::dec << "cycles = " << st.cycles << "\n";

        for (std::size_t i = 0; i < st.r.size(); ++i)
        {
            std::cout << "R" << std::setw(2) << std::setfill('0') << i
                      << "    = 0x" << std::hex << std::uppercase
                      << std::setw(4) << std::setfill('0') << st.r[i]
                      << " (" << std::dec << st.r[i] << ")\n";
        }
    }
} // namespace

int main(int argc, char **argv)
{
    if (argc < 2)
    {
        std::cerr << "Usage: aether_cli <program.asm|program.txt|program.aex> [output.aex]\n";
        return 1;
    }

    const std::filesystem::path input_path{argv[1]};
    const std::string ext = to_lower_ext(input_path);

    aether::memory::Memory mem{};
    aether::aex::Header loaded_header{};

    if (ext == ".aex")
    {
        const aether::aex::LoadResult load_res =
            aether::aex::load_aex_file(input_path.string(), mem);
        if (!load_res.ok())
        {
            std::cerr << "Failed to load .aex file '" << input_path.string() << "': "
                      << load_res.error << "\n";
            return 1;
        }
        loaded_header = load_res.header;
    }
    else
    {
        aether::asmbl::AssembleOptions opts{};
        const aether::asmbl::AssembleResult asm_res =
            aether::asmbl::assemble_file(input_path.string(), opts);

        if (!asm_res.ok())
        {
            print_diagnostics(asm_res.diagnostics);
            if (!asm_res.aex_image.ok())
            {
                std::cerr << "Image build error: " << asm_res.aex_image.error << "\n";
            }
            return 1;
        }

        std::filesystem::path out_aex_path;
        if (argc >= 3)
        {
            out_aex_path = argv[2];
        }
        else
        {
            out_aex_path = input_path;
            out_aex_path.replace_extension(".aex");
        }

        std::string write_err;
        if (!aether::aex::write_aex_file(
                out_aex_path.string(),
                asm_res.aex_image.bytes.data(),
                asm_res.aex_image.bytes.size(),
                write_err))
        {
            std::cerr << "Failed to write .aex file '" << out_aex_path.string()
                      << "': " << write_err << "\n";
            return 1;
        }

        const aether::aex::LoadResult load_res =
            aether::aex::load_aex_file(out_aex_path.string(), mem);
        if (!load_res.ok())
        {
            std::cerr << "Failed to load generated .aex file '" << out_aex_path.string()
                      << "': " << load_res.error << "\n";
            return 1;
        }
        loaded_header = load_res.header;
    }

    aether::cpu::Cpu cpu{mem};
    cpu.state().pc = loaded_header.entry_point;

    aether::cpu::StepResult step_res{};
    while (true)
    {
        step_res = cpu.step();
        if (!step_res.ok())
        {
            std::cerr << "Execution fault | PC=0x"
                      << std::hex << std::uppercase << std::setw(4) << std::setfill('0')
                      << step_res.state.pc
                      << " | cpu_fault=" << static_cast<unsigned>(step_res.cpu_fault.code)
                      << " | bus_fault=" << static_cast<unsigned>(step_res.bus_fault.code)
                      << "\n";
            print_cpu_state(step_res.state);
            return 1;
        }
        if (step_res.halted())
        {
            break;
        }
    }

    std::cout << "Halted cleanly\n";
    print_cpu_state(step_res.state);
    return 0;
}