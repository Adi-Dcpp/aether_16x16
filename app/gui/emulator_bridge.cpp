#include "emulator_bridge.hpp"

#include "aether/aex.hpp"
#include "aether/isa.hpp"

#include <QFile>
#include <QFileInfo>
#include <QVariantMap>

#include <algorithm>
#include <array>
#include <iomanip>
#include <sstream>
#include <string>

namespace
{
    QString formatHex(quint16 value)
    {
        std::ostringstream oss;
        oss << "0x" << std::hex << std::uppercase << std::setfill('0') << std::setw(4) << value;
        return QString::fromStdString(oss.str());
    }

    QString formatHex8(std::uint8_t value)
    {
        std::ostringstream oss;
        oss << "0x" << std::hex << std::uppercase << std::setw(2) << std::setfill('0')
            << static_cast<unsigned>(value);
        return QString::fromStdString(oss.str());
    }

    QString formatFlags(std::uint8_t flags)
    {
        // Matches AETHER-16 status bits: Z (Zero), N (Negative), C (Carry), V (Overflow)
        const auto bitChar = [flags](int bit, char setChar) -> char
        {
            return ((flags & (1u << bit)) != 0u) ? setChar : '-';
        };
        QString summary;
        summary.append(bitChar(0, 'Z'));
        summary.append(' ');
        summary.append(bitChar(1, 'N'));
        summary.append(' ');
        summary.append(bitChar(2, 'C'));
        summary.append(' ');
        summary.append(bitChar(3, 'V'));
        summary.append(QStringLiteral(" ("));
        summary.append(formatHex8(flags));
        summary.append(')');
        return summary;
    }

    QString formatDecodedIr(std::uint16_t ir)
    {
        const auto inst = aether::decode_instruction(ir);
        std::ostringstream oss;
        oss << aether::opcode_name(inst.op)
            << " | rd=R" << static_cast<unsigned>(inst.rd)
            << " rs=R" << static_cast<unsigned>(inst.rs)
            << " mode=" << static_cast<unsigned>(inst.mode);
        return QString::fromStdString(oss.str());
    }
}

EmulatorBridge::EmulatorBridge(QObject *parent)
    : QObject(parent)
{
    resetAll();
}

QString EmulatorBridge::pcHex() const
{
    return formatHex16(cpu_.state().pc);
}

QString EmulatorBridge::spHex() const
{
    return formatHex16(cpu_.state().sp);
}

QString EmulatorBridge::flagsSummary() const
{
    return formatFlags(cpu_.state().flags);
}

qulonglong EmulatorBridge::cycles() const
{
    return static_cast<qulonglong>(cpu_.state().cycles);
}

bool EmulatorBridge::halted() const
{
    return cpu_.state().halted;
}

bool EmulatorBridge::hasFault() const
{
    return cpu_.state().fault.code != aether::cpu::CpuFaultCode::None;
}

QString EmulatorBridge::statusText() const
{
    return statusText_;
}

QVariantList EmulatorBridge::diagnostics() const
{
    return diagnostics_;
}

QVariantList EmulatorBridge::registers() const
{
    const auto &st = cpu_.state();
    QVariantList list;
    list.reserve(static_cast<qsizetype>(st.r.size()));

    for (std::size_t i = 0; i < st.r.size(); ++i)
    {
        const std::uint16_t val = st.r[i];
        QVariantMap entry;
        entry.insert(QStringLiteral("index"), static_cast<int>(i));
        entry.insert(QStringLiteral("name"), QStringLiteral("R%1").arg(static_cast<int>(i), 2, 10, QChar('0')));
        entry.insert(QStringLiteral("hex"), formatHex16(val));
        entry.insert(QStringLiteral("dec"), static_cast<int>(val));
        entry.insert(QStringLiteral("irDecoded"), i == 0 ? formatDecodedIr(st.ir) : QString{});
        list.push_back(entry);
    }

    return list;
}

bool EmulatorBridge::assembleAndLoad(const QString &source)
{
    diagnostics_.clear();

    aether::asmbl::AssembleOptions opts{};
    opts.load_address = aether::memory::kFlashStart;
    opts.entry_point = aether::memory::kFlashStart;

    const std::string utf8Source = source.toStdString();
    const auto result = aether::asmbl::assemble_source(utf8Source, "<playground>", opts);

    for (const auto &diag : result.diagnostics)
    {
        QVariantMap item;
        item.insert(QStringLiteral("file"), QString::fromStdString(diag.file));
        item.insert(QStringLiteral("line"), static_cast<qulonglong>(diag.line));
        item.insert(QStringLiteral("column"), static_cast<qulonglong>(diag.column));
        item.insert(QStringLiteral("message"), QString::fromStdString(diag.message));
        diagnostics_.push_back(item);
    }

    if (!result.ok())
    {
        statusText_ = QStringLiteral("Assembly failed with %1 diagnostic(s).")
                          .arg(diagnostics_.size());
        emit statusChanged();
        return false;
    }

    mem_.reset();
    if (!mem_.load_bytes(opts.load_address, result.code.data(), result.code.size()))
    {
        statusText_ = QStringLiteral("Failed to load assembled bytes into memory.");
        emit statusChanged();
        return false;
    }

    entryPoint_ = opts.entry_point;
    programLoaded_ = true;
    cpu_.reset();
    auto st = cpu_.state();
    st.pc = entryPoint_;
    cpu_.set_state(st);

    statusText_ = QStringLiteral("Assembled and loaded %1 byte(s) at %2.")
                      .arg(result.code.size())
                      .arg(formatHex16(entryPoint_));
    refreshState();
    return true;
}
bool EmulatorBridge::loadAexFile(const QUrl &fileUrl)
{
    diagnostics_.clear();

    const QString localPath = fileUrl.isLocalFile() ? fileUrl.toLocalFile() : fileUrl.toString();
    QFile file(localPath);
    if (!file.open(QIODevice::ReadOnly))
    {
        statusText_ = QStringLiteral("Could not open .aex file: %1").arg(localPath);
        emit statusChanged();
        return false;
    }

    const QByteArray raw = file.readAll();
    const auto *bytes = reinterpret_cast<const std::uint8_t *>(raw.constData());
    const auto size = static_cast<std::size_t>(raw.size());

    mem_.reset();
    const auto loadRes = aether::aex::load_aex_bytes(bytes, size, mem_);
    if (!loadRes.ok())
    {
        statusText_ = QStringLiteral("Invalid .aex image: %1")
                          .arg(QString::fromStdString(loadRes.error));
        emit statusChanged();
        return false;
    }

    entryPoint_ = loadRes.header.entry_point;
    programLoaded_ = true;
    cpu_.reset();
    auto st = cpu_.state();
    st.pc = entryPoint_;
    cpu_.set_state(st);

    statusText_ = QStringLiteral("Loaded %1 (%2 byte(s), entry %3).")
                      .arg(QFileInfo(localPath).fileName())
                      .arg(loadRes.header.code_size)
                      .arg(formatHex16(entryPoint_));
    refreshState();
    return true;
}

bool EmulatorBridge::stepInstruction()
{
    if (!programLoaded_)
    {
        statusText_ = QStringLiteral("No program loaded — click Assemble & Load first.");
        emit statusChanged();
        return false;
    }

    const auto res = cpu_.step();
    if (!res.ok())
    {
        statusText_ = QStringLiteral("Fault at %1 (%2)")
                          .arg(formatHex16(res.state.pc))
                          .arg(formatDecodedIr(res.state.ir));
        refreshState();
        return false;
    }

    if (res.halted())
    {
        statusText_ = QStringLiteral("Halted at %1 after %2 cycle(s).")
                          .arg(formatHex16(res.state.pc))
                          .arg(static_cast<qulonglong>(res.state.cycles));
    }
    else
    {
        statusText_ = QStringLiteral("Stepped -> PC %1 | IR: %2")
                          .arg(formatHex16(res.state.pc))
                          .arg(formatDecodedIr(res.state.ir));
    }

    refreshState();
    return true;
}

bool EmulatorBridge::runProgram(int maxSteps)
{
    if (!programLoaded_)
    {
        statusText_ = QStringLiteral("No program loaded — click Assemble & Load first.");
        emit statusChanged();
        return false;
    }

    const int budget = std::max(1, maxSteps);
    int stepsExecuted = 0;

    while (stepsExecuted < budget)
    {
        const auto res = cpu_.step();
        ++stepsExecuted;

        if (!res.ok())
        {
            statusText_ = QStringLiteral("Execution fault at %1 after %2 step(s).")
                              .arg(formatHex16(res.state.pc))
                              .arg(stepsExecuted);
            refreshState();
            return false;
        }

        if (res.halted())
        {
            statusText_ = QStringLiteral("Program halted after %1 step(s) (%2 cycle(s)).")
                              .arg(stepsExecuted)
                              .arg(static_cast<qulonglong>(res.state.cycles));
            refreshState();
            return true;
        }
    }

    statusText_ = QStringLiteral("Paused after step limit (%1 step(s)) at PC %2.")
                      .arg(budget)
                      .arg(formatHex16(cpu_.state().pc));
    refreshState();
    return true;
}

void EmulatorBridge::resetCpu()
{
    cpu_.reset();
    if (programLoaded_)
    {
        auto st = cpu_.state();
        st.pc = entryPoint_;
        cpu_.set_state(st);
    }
    statusText_ = QStringLiteral("CPU reset to entry %1.").arg(formatHex16(cpu_.state().pc));
    refreshState();
}

void EmulatorBridge::resetAll()
{
    mem_.reset();
    cpu_.reset();
    diagnostics_.clear();
    entryPoint_ = aether::memory::kFlashStart;
    programLoaded_ = false;
    statusText_ = QStringLiteral("Ready — write or pick a sample program and click Assemble & Load.");
    refreshState();
}

QString EmulatorBridge::readMemoryHex(int startAddr, int length) const
{
    if (length <= 0)
    {
        return QString{};
    }

    const int clampedStart = std::clamp(startAddr, 0, static_cast<int>(aether::memory::kMemorySize - 1));
    const int maxLen = static_cast<int>(aether::memory::kMemorySize) - clampedStart;
    const int clampedLen = std::clamp(length, 1, maxLen);

    std::ostringstream oss;
    for (int offset = 0; offset < clampedLen; ++offset)
    {
        if (offset % 16 == 0)
        {
            if (offset > 0)
            {
                oss << '\n';
            }
            const auto rowAddr = static_cast<std::uint16_t>(clampedStart + offset);
            oss << "0x" << std::hex << std::uppercase << std::setw(4) << std::setfill('0')
                << static_cast<unsigned>(rowAddr) << ": ";
        }
        else
        {
            oss << ' ';
        }

        const auto addr = static_cast<std::uint16_t>(clampedStart + offset);
        const auto res = mem_.read8(addr);
        const std::uint8_t byteVal = res.ok() ? res.value : 0u;
        oss << std::hex << std::uppercase << std::setw(2) << std::setfill('0')
            << static_cast<unsigned>(byteVal);
    }

    return QString::fromStdString(oss.str());
}

bool EmulatorBridge::writeRamByte(int addr, int value)
{
    if (addr < 0 || addr >= static_cast<int>(aether::memory::kMemorySize))
    {
        statusText_ = QStringLiteral("Address out of 16-bit range.");
        emit statusChanged();
        return false;
    }

    if (value < 0 || value > 0xFF)
    {
        statusText_ = QStringLiteral("Byte value must be between 0 and 255 (0x00–0xFF).");
        emit statusChanged();
        return false;
    }

    const auto uAddr = static_cast<std::uint16_t>(addr);
    const auto uVal = static_cast<std::uint8_t>(value);
    const auto fault = mem_.write8(uAddr, uVal);

    if (!fault.ok())
    {
        statusText_ = QStringLiteral("Write rejected at %1 (Flash is read-only during execution).")
                          .arg(formatHex16(uAddr));
        emit statusChanged();
        return false;
    }

    statusText_ = QStringLiteral("Wrote %1 to %2.").arg(formatHex8(uVal)).arg(formatHex16(uAddr));
    refreshState();
    return true;
}

void EmulatorBridge::refreshState()
{
    emit stateChanged();
    emit statusChanged();
}