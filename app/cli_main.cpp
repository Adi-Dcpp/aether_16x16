        #include "aether/aex.hpp"
        #include "aether/assembler.hpp"
        #include "aether/cpu.hpp"
        #include "aether/isa.hpp"
        #include "aether/memory.hpp"

        #include <algorithm>
        #include <cctype>
        #include <cstdint>
        #include <iomanip>
        #include <iostream>
        #include <sstream>
        #include <string>
        #include <string_view>
        #include <unordered_set>
        #include <vector>

        namespace
        {
            std::string to_lower(std::string_view str)
            {
                std::string result(str);
                std::transform(result.begin(), result.end(), result.begin(), [](unsigned char c)
                            { return std::tolower(c); });
                return result;
            }

            bool ends_with_ci(std::string_view str, std::string_view suffix)
            {
                if (str.size() < suffix.size())
                {
                    return false;
                }
                const std::string_view tail = str.substr(str.size() - suffix.size());
                for (std::size_t i = 0; i < suffix.size(); ++i)
                {
                    if (std::tolower(static_cast<unsigned char>(tail[i])) !=
                        std::tolower(static_cast<unsigned char>(suffix[i])))
                    {
                        return false;
                    }
                }
                return true;
            }

            bool parse_u16_any(std::string &tok, std::uint16_t& out)
            {
                try
                {
                    std::size_t idx = 0;
                    const std::int64_t val = std::stoll(tok, &idx, 0);
                    if (idx != tok.size() || val < 0 || val > 0xFFFF)
                    {
                        return false;
                    }
                    out = static_cast<std::uint16_t>(val);
                    return true;
                }
                catch (...)
                {
                    return false;
                }
            }

            std::string derive_path(const std::string &input_path)
            {
                const std::size_t dot = input_path.find_last_of('.');
                const std::size_t slash = input_path.find_last_of("/\\");
                if (dot != std::string::npos && (slash == std::string::npos || dot > slash))
                {
                    return input_path.substr(0, dot) + ".aex";
                }
                return input_path + ".aex";
            }

            void print_hex16(std::uint16_t v)
            {
                std::cout << "0x" << std::hex << std::uppercase << std::setfill('0') << std::setw(4) << static_cast<unsigned>(v) << std::dec;
            }

            void print_hex8(std::uint8_t v)
            {
                std::cout << "0x" << std::hex << std::uppercase << std::setfill('0') << std::setw(2) << static_cast<unsigned>(v) << std::dec;
            }

            void print_registers(const aether::cpu::CpuState &st)
            {
                std::cout << "PC=";
                print_hex16(st.pc);
                std::cout << "  SP=";
                print_hex16(st.sp);
                std::cout << "  FLAGS=";
                print_hex8(st.flags);
                std::cout << "  cycles=" << st.cycles
                        << "  halted=" << (st.halted ? "true" : "false") << "\n";

                for (std::size_t i = 0; i < st.r.size(); ++i)
                {
                    std::cout << "R" << std::setw(2) << std::setfill('0') << i << "=";
                    print_hex16(st.r[i]);
                    std::cout << " (" << st.r[i] << ")";
                    std::cout << ((i % 4 == 3) ? "\n" : "  ");
                }
            }

            void print_next_inst(const aether::memory::Memory &mem, std::uint16_t pc)
            {
                const auto word_res = mem.read16(pc);
                std::cout << "Next @ ";
                print_hex16(pc);
                if (!word_res.ok())
                {
                    std::cout << " : <bus read fault>\n";
                    return;
                }
                const aether::DecodedInstruction inst = aether::decode_instruction(word_res.value);
                std::cout << " : word=";
                print_hex16(word_res.value);
                std::cout << "  op=" << static_cast<unsigned>(inst.op)
                        << "  rd=R" << static_cast<unsigned>(inst.rd)
                        << "  rs=R" << static_cast<unsigned>(inst.rs)
                        << "  mode=" << static_cast<unsigned>(inst.mode);

                if (inst.mode == aether::AddrMode::Immediate16 || inst.mode == aether::AddrMode::MemDirect)
                {
                    const std::uint16_t ext_addr = static_cast<std::uint16_t>(pc + 2u);
                    const auto ext_res = mem.read16(ext_addr);
                    if (ext_res.ok())
                    {
                        std::cout << "  ext16=";
                        print_hex16(ext_res.value);
                    }
                }
                std::cout << "\n";
            }

            void print_mem_dump(const aether::memory::Memory &mem, std::uint16_t start, std::size_t count)
            {
                for (std::size_t offset = 0; offset < count; offset += 8)
                {
                    const std::uint16_t row_addr = static_cast<std::uint16_t>((start + offset) & 0xFFFFu);
                    print_hex16(row_addr);
                    std::cout << ":";
                    const std::size_t line_bytes = std::min<std::size_t>(8, count - offset);
                    for (std::size_t i = 0; i < line_bytes; ++i)
                    {
                        const std::uint16_t addr = static_cast<std::uint16_t>((start + offset + i) & 0xFFFFu);
                        std::cout << " ";
                        print_hex8(mem.read8(addr).value);
                    }
                    std::cout << "\n";
                }
            }

            bool prepare_program(
                const std::string &path,
                aether::memory::Memory &mem,
                std::uint16_t &out_entry)
            {
                aether::asmbl::AssembleOptions opts{};
                if (ends_with_ci(path, ".aex"))
                {
                    const aether::aex::LoadResult load_res = aether::aex::load_aex_file(path, mem);
                    if (!load_res.ok())
                    {
                        std::cerr << "Failed to load .aex '" << path << "': " << load_res.error << "\n";
                        return false;
                    }
                    out_entry = load_res.header.entry_point;
                    return true;
                }

                const aether::asmbl::AssembleResult asm_res = aether::asmbl::assemble_file(path, opts);
                for (const auto &d : asm_res.diagnostics)
                {
                    std::cerr << d.file << ":" << d.line << ":" << d.column << ": error: " << d.message << "\n";
                }
                if (!asm_res.ok())
                {
                    return false;
                }

                const std::string aex_path = derive_path(path);
                std::string write_err;
                if (!aether::aex::write_aex_file(
                        aex_path,
                        asm_res.aex_image.bytes.data(),
                        asm_res.aex_image.bytes.size(),
                        write_err))
                {
                    std::cerr << "Failed to write '" << aex_path << "': " << write_err << "\n";
                    return false;
                }

                const aether::aex::LoadResult load_res = aether::aex::load_aex_file(aex_path, mem);
                if (!load_res.ok())
                {
                    std::cerr << "Failed to load '" << aex_path << "': " << load_res.error << "\n";
                    return false;
                }

                out_entry = load_res.header.entry_point;
                return true;
            }

            void print_help()
            {
                std::cout << "Debugger commands:\n"
                        << "  step [n] (s)     Step n instructions (default 1)\n"
                        << "  run (c)          Run until HALT, fault, or breakpoint\n"
                        << "  regs (r)         Print CPU registers, PC, SP, FLAGS, and cycles\n"
                        << "  next (n)         Inspect instruction at current PC\n"
                        << "  mem <addr> [len] Dump memory bytes (default len = 16)\n"
                        << "  break <addr> (b) Toggle breakpoint at hex/dec address\n"
                        << "  reset            Reset CPU state to entry point\n"
                        << "  help (h)         Show this help\n"
                        << "  quit (q)         Exit debugger\n";
            }

            void report_fault(const aether::cpu::StepResult &res)
            {
                std::cerr << "Execution fault at ";
                print_hex16(res.state.pc);
                std::cerr << " | cpu_fault=" << static_cast<unsigned>(res.cpu_fault.code)
                        << " | bus_fault=" << static_cast<unsigned>(res.bus_fault.code) << "\n";
            }

            int run_normal(aether::memory::Memory &mem, aether::cpu::Cpu &cpu, std::uint16_t entry)
            {
                cpu.reset();
                cpu.state().pc = entry;

                aether::cpu::StepResult last{};
                constexpr std::uint64_t kMaxExecutionSteps = 10'000'000u;
                std::uint64_t steps = 0;
                while (steps < kMaxExecutionSteps)
                {
                    last = cpu.step();
                    ++steps;
                    if (!last.ok())
                    {
                        report_fault(last);
                        print_registers(last.state);
                        return 1;
                    }
                    if (last.halted())
                    {
                        break;
                    }
                }
                if (!cpu.state().halted)
                {
                    std::cerr << "Execution limit reached (" << kMaxExecutionSteps
                              << " steps) | possible infinite loop\n";
                    print_registers(cpu.state());
                    return 1;
                }

                std::cout << "Halted cleanly\n";
                print_registers(last.state);
                return 0;
            }

            int run_debugger(const aether::memory::Memory &mem, aether::cpu::Cpu &cpu, std::uint16_t entry)
            {
                std::unordered_set<std::uint16_t> breakpoints;

                auto do_reset = [&]()
                {
                    cpu.reset();
                    cpu.state().pc = entry;
                    std::cout << "Reset to entry ";
                    print_hex16(entry);
                    std::cout << "\n";
                    print_next_inst(mem, cpu.state().pc);
                };

                do_reset();
                print_help();

                std::string line;
                while (true)
                {
                    std::cout << "(aether-dbg) " << std::flush;
                    if (!std::getline(std::cin, line))
                    {
                        break;
                    }

                    std::istringstream iss(line);
                    std::string cmd;
                    if (!(iss >> cmd))
                    {
                        continue;
                    }
                    cmd = to_lower(cmd);

                    if (cmd == "q" || cmd == "quit" || cmd == "exit")
                    {
                        break;
                    }
                    if (cmd == "h" || cmd == "help")
                    {
                        print_help();
                    }
                    else if (cmd == "r" || cmd == "regs")
                    {
                        print_registers(cpu.state());
                    }
                    else if (cmd == "n" || cmd == "next")
                    {
                        print_next_inst(mem, cpu.state().pc);
                    }
                    else if (cmd == "reset")
                    {
                        do_reset();
                    }
                    else if (cmd == "b" || cmd == "break")
                    {
                        std::string addr_tok;
                        std::uint16_t addr = 0;
                        if (!(iss >> addr_tok) || !parse_u16_any(addr_tok, addr))
                        {
                            std::cout << "Usage: break <addr>\n";
                            continue;
                        }
                        if (breakpoints.erase(addr) > 0)
                        {
                            std::cout << "Removed breakpoint at ";
                            print_hex16(addr);
                            std::cout << "\n";
                        }
                        else
                        {
                            breakpoints.insert(addr);
                            std::cout << "Set breakpoint at ";
                            print_hex16(addr);
                            std::cout << "\n";
                        }
                    }
                    else if (cmd == "mem")
                    {
                        std::string addr_tok, len_tok;
                        std::uint16_t addr = 0;
                        std::size_t len = 16;
                        if (!(iss >> addr_tok) || !parse_u16_any(addr_tok, addr))
                        {
                            std::cout << "Usage: mem <addr> [len]\n";
                            continue;
                        }
                        if (iss >> len_tok)
                        {
                            std::uint16_t parsed_len = 0;
                            if (!parse_u16_any(len_tok, parsed_len) || parsed_len == 0)
                            {
                                std::cout << "Invalid length\n";
                                continue;
                            }
                            len = parsed_len;
                        }
                        print_mem_dump(mem, addr, len);
                    }
                    else if (cmd == "s" || cmd == "step")
                    {
                        std::string count_tok;
                        std::size_t steps = 1;
                        if (iss >> count_tok)
                        {
                            std::uint16_t parsed_n = 0;
                            if (!parse_u16_any(count_tok, parsed_n) || parsed_n == 0)
                            {
                                std::cout << "Invalid step count\n";
                                continue;
                            }
                            steps = parsed_n;
                        }

                        for (std::size_t i = 0; i < steps; ++i)
                        {
                            const aether::cpu::StepResult res = cpu.step();
                            if (!res.ok())
                            {
                                report_fault(res);
                                print_registers(res.state);
                                break;
                            }
                            if (res.halted())
                            {
                                std::cout << "Halted at ";
                                print_hex16(res.state.pc);
                                std::cout << " (cycles=" << res.state.cycles << ")\n";
                                print_registers(res.state);
                                break;
                            }
                        }
                        if (!cpu.state().halted && cpu.state().fault.code == aether::cpu::CpuFaultCode::None)
                        {
                            print_registers(cpu.state());
                            print_next_inst(mem, cpu.state().pc);
                        }
                    }
                    else if (cmd == "c" || cmd == "run")
                    {
                        bool first_step = true;
                        constexpr std::uint64_t kMaxExecutionSteps = 10'000'000u;
                        std::uint64_t steps = 0;
                        while (steps < kMaxExecutionSteps)
                        {
                            const std::uint16_t pc_now = cpu.state().pc;
                            if (!first_step && breakpoints.find(pc_now) != breakpoints.end())
                            {
                                std::cout << "Hit breakpoint at ";
                                print_hex16(pc_now);
                                std::cout << "\n";
                                print_registers(cpu.state());
                                print_next_inst(mem, pc_now);
                                break;
                            }
                            first_step = false;

                            const aether::cpu::StepResult res = cpu.step();
                            ++steps;
                            if (!res.ok())
                            {
                                report_fault(res);
                                print_registers(res.state);
                                break;
                            }
                            if (res.halted())
                            {
                                std::cout << "Halted cleanly\n";
                                print_registers(res.state);
                                break;
                            }
                        }
                        if (steps == kMaxExecutionSteps && !cpu.state().halted &&
                            cpu.state().fault.code == aether::cpu::CpuFaultCode::None)
                        {
                            std::cout << "Execution limit reached (" << kMaxExecutionSteps
                                      << " steps) | possible infinite loop\n";
                            print_registers(cpu.state());
                        }
                    }
                    else
                    {
                        std::cout << "Unknown command '" << cmd << "'. Type 'help' for commands.\n";
                    }
                }

                return 0;
            }

        } //  namespace

        int main(int argc, char **argv)
        {
            bool debug_mode = false;
            std::string file_path;

            for (int i = 1; i < argc; ++i)
            {
                const std::string_view arg = argv[i];
                if (arg == "--debug" || arg == "-d")
                {
                    debug_mode = true;
                }
                else if (arg == "--help" || arg == "-h")
                {
                    std::cout << "Usage: aether_cli [--debug|-d] <program.asm|program.txt|program.aex>\n";
                    return 0;
                }
                else if (file_path.empty())
                {
                    file_path = std::string(arg);
                }
                else
                {
                    std::cerr << "Unexpected extra argument: " << arg << "\n";
                    return 1;
                }
            }

            if (file_path.empty())
            {
                std::cerr << "Usage: aether_cli [--debug|-d] <program.asm|program.txt|program.aex>\n";
                return 1;
            }

            aether::memory::Memory mem{};
            std::uint16_t entry_point = aether::memory::kFlashStart;
            if (!prepare_program(file_path, mem, entry_point))
            {
                return 1;
            }

            aether::cpu::Cpu cpu{mem};
            if (debug_mode)
            {
                return run_debugger(mem, cpu, entry_point);
            }
            return run_normal(mem, cpu, entry_point);
        }