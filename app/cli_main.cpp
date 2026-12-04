#include "aether/cpu.hpp"
#include "aether/isa.hpp"
#include "aether/memory.hpp"

#include <cstddef>
#include <cstdint>
#include <iomanip>
#include <iostream>
#include <vector>

namespace
{
    void append_u16_le(std::vector<std::uint8_t> &bytes, std::uint16_t word)
    {
        bytes.push_back(static_cast<std::uint8_t>(word & 0x00FFu));
        bytes.push_back(static_cast<std::uint8_t>((word >> 8) & 0x00FFu));
    }

    void emit_inst(
        std::vector<std::uint8_t> &bytes,
        aether::OpCode op,
        aether::Reg rd = aether::Reg::R0,
        aether::Reg rs = aether::Reg::R0,
        aether::AddrMode mode = aether::AddrMode::RegOrImplicit)
    {
        append_u16_le(bytes, aether::encode_instruction(op, rd, rs, mode));
    }

    void emit_imm16(
        std::vector<std::uint8_t> &bytes,
        aether::OpCode op,
        aether::Reg rd,
        std::uint16_t imm16)
    {
        emit_inst(bytes, op, rd, aether::Reg::R0, aether::AddrMode::Immediate16);
        append_u16_le(bytes, imm16);
    }
} // namespace

int main()
{
    using aether::AddrMode;
    using aether::OpCode;
    using aether::Reg;

    // Program:
    //   MOV R1, 5
    //   MOV R2, 3
    //   ADD R1, R2
    //   HALT
    std::vector<std::uint8_t> program;
    emit_imm16(program, OpCode::MOV, Reg::R1, 5u);
    emit_imm16(program, OpCode::MOV, Reg::R2, 3u);
    emit_inst(program, OpCode::ADD, Reg::R1, Reg::R2, AddrMode::RegOrImplicit);
    emit_inst(program, OpCode::HALT, Reg::R0, Reg::R0, AddrMode::RegOrImplicit);

    aether::memory::Memory mem{};
    if (!mem.load_bytes(aether::memory::kFlashStart, program.data(), program.size()))
    {
        std::cerr << "Failed to load program into memory\n";
        return 1;
    }

    aether::cpu::Cpu cpu{mem};
    aether::cpu::StepResult step_res{};

    while (true)
    {
        step_res = cpu.step();
        if (!step_res.ok())
        {
            std::cerr << "Execution fault | PC=0x"
                      << std::hex << std::uppercase << std::setw(4) << std::setfill('0') << step_res.state.pc
                      << " | cpu_fault=" << static_cast<unsigned>(step_res.cpu_fault.code)
                      << " | bus_fault=" << static_cast<unsigned>(step_res.bus_fault.code) << "\n";
            return 1;
        }
        if (step_res.halted())
        {
            break;
        }
    }

    const auto &st = step_res.state;
    std::cout << "Halted cleanly\n"
              << "R1     = " << st.r[static_cast<std::size_t>(Reg::R1)] << "\n"
              << "R2     = " << st.r[static_cast<std::size_t>(Reg::R2)] << "\n"
              << "PC     = 0x" << std::hex << std::uppercase << std::setw(4) << std::setfill('0') << st.pc << "\n"
              << "FLAGS  = 0x" << std::hex << std::uppercase << std::setw(2) << std::setfill('0')
              << static_cast<unsigned>(st.flags) << "\n"
              << std::dec << "cycles = " << st.cycles << "\n";

    return 0;
}