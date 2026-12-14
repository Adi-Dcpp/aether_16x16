#include "emulator_bridge.hpp"

#include "aether/aex.hpp"
#include "aether/isa.hpp"

#include <QDir>
#include <QFile>
#include <QFileDialog>
#include <QFileInfo>
#include <QSaveFile>
#include <QVariantMap>

#include <algorithm>
#include <iomanip>
#include <sstream>

namespace
{
    QString formatHex16(std::uint16_t value)
    {
        std::ostringstream stream;
        stream << "0x" << std::hex << std::uppercase << std::setfill('0')
               << std::setw(4) << static_cast<unsigned>(value);
        return QString::fromStdString(stream.str());
    }

    QString formatHex8(std::uint8_t value)
    {
        std::ostringstream stream;
        stream << "0x" << std::hex << std::uppercase << std::setfill('0')
               << std::setw(2) << static_cast<unsigned>(value);
        return QString::fromStdString(stream.str());
    }

    QString formatFlags(std::uint8_t flags)
    {
        const auto flag = [flags](unsigned bit, char name) {
            return (flags & (1u << bit)) != 0u ? name : '-';
        };
        QString summary;
        summary.append(flag(0, 'Z'));
        summary.append(' ');
        summary.append(flag(2, 'N'));
        summary.append(' ');
        summary.append(flag(1, 'C'));
        summary.append(' ');
        summary.append(flag(3, 'V'));
        summary.append(QStringLiteral(" (%1)").arg(formatHex8(flags)));
        return summary;
    }

    QString formatDecodedIr(std::uint16_t ir)
    {
        const auto instruction = aether::decode_instruction(ir);
        return QStringLiteral("Opcode %1 | rd=R%2 rs=R%3 mode=%4")
            .arg(static_cast<unsigned>(instruction.op))
            .arg(static_cast<unsigned>(instruction.rd))
            .arg(static_cast<unsigned>(instruction.rs))
            .arg(static_cast<unsigned>(instruction.mode));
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
    return !cpu_.state().fault.ok();
}

QString EmulatorBridge::statusText() const
{
    return statusText_;
}

QString EmulatorBridge::assemblyFilePath() const
{
    return assemblyFilePath_;
}

QString EmulatorBridge::assemblySource() const
{
    return assemblySource_;
}

QVariantList EmulatorBridge::diagnostics() const
{
    return diagnostics_;
}

QVariantList EmulatorBridge::registers() const
{
    const auto &state = cpu_.state();
    QVariantList list;
    for (std::size_t index = 0; index < state.r.size(); ++index)
    {
        const auto value = state.r[index];
        QVariantMap entry;
        entry.insert(QStringLiteral("index"), static_cast<int>(index));
        entry.insert(QStringLiteral("name"),
                     QStringLiteral("R%1").arg(static_cast<int>(index), 2, 10, QChar('0')));
        entry.insert(QStringLiteral("hex"), formatHex16(value));
        entry.insert(QStringLiteral("dec"), static_cast<int>(value));
        entry.insert(QStringLiteral("irDecoded"),
                     index == 0 ? formatDecodedIr(state.ir) : QString{});
        list.push_back(entry);
    }
    return list;
}

bool EmulatorBridge::openAssemblyFile(const QUrl &fileUrl)
{
    if (!fileUrl.isLocalFile())
    {
        statusText_ = QStringLiteral("Assembly files must be opened from a local path.");
        refreshState();
        return false;
    }

    const QString path = QFileInfo(fileUrl.toLocalFile()).absoluteFilePath();
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly))
    {
        statusText_ = QStringLiteral("Could not open source file: %1").arg(file.errorString());
        refreshState();
        return false;
    }

    const QByteArray contents = file.readAll();
    if (file.error() != QFile::NoError)
    {
        statusText_ = QStringLiteral("Could not read source file: %1").arg(file.errorString());
        refreshState();
        return false;
    }

    assemblyFilePath_ = path;
    assemblySource_ = QString::fromUtf8(contents);
    diagnostics_.clear();
    statusText_ = QStringLiteral("Opened %1").arg(QFileInfo(path).fileName());
    refreshState();
    return true;
}

bool EmulatorBridge::saveAssemblyFile(const QString &source)
{
    if (assemblyFilePath_.isEmpty())
    {
        statusText_ = QStringLiteral("Choose Save As to give this source file a location.");
        refreshState();
        return false;
    }

    return saveAssemblyFileAs(QUrl::fromLocalFile(assemblyFilePath_), source);
}

bool EmulatorBridge::saveAssemblyFileAs(const QUrl &fileUrl, const QString &source)
{
    if (!fileUrl.isLocalFile())
    {
        statusText_ = QStringLiteral("Assembly files must be saved to a local path.");
        refreshState();
        return false;
    }

    QString path = fileUrl.toLocalFile();
    if (QFileInfo(path).suffix().compare(QStringLiteral("asm"), Qt::CaseInsensitive) != 0)
    {
        path += QStringLiteral(".asm");
    }
    path = QFileInfo(path).absoluteFilePath();

    QString error;
    if (!writeFileAtomically(path, source.toUtf8(), error))
    {
        statusText_ = QStringLiteral("Could not save source file: %1").arg(error);
        refreshState();
        return false;
    }

    assemblyFilePath_ = path;
    assemblySource_ = source;
    statusText_ = QStringLiteral("Saved %1").arg(QFileInfo(path).fileName());
    refreshState();
    return true;
}

bool EmulatorBridge::openAssemblyFileDialog()
{
    const QString initialDirectory = assemblyFilePath_.isEmpty()
        ? QDir::homePath()
        : QFileInfo(assemblyFilePath_).absolutePath();
    const QString path = QFileDialog::getOpenFileName(
        nullptr,
        QStringLiteral("Open AETHER-16 assembly source"),
        initialDirectory,
        QStringLiteral("Assembly source (*.asm);;Text files (*.txt);;All files (*)"),
        nullptr,
        QFileDialog::DontUseNativeDialog);
    return !path.isEmpty() && openAssemblyFile(QUrl::fromLocalFile(path));
}

bool EmulatorBridge::saveAssemblyFileDialog(const QString &source)
{
    const QString initialPath = assemblyFilePath_.isEmpty()
        ? QDir::home().filePath(QStringLiteral("untitled.asm"))
        : assemblyFilePath_;
    const QString path = QFileDialog::getSaveFileName(
        nullptr,
        QStringLiteral("Save AETHER-16 assembly source"),
        initialPath,
        QStringLiteral("Assembly source (*.asm)"),
        nullptr,
        QFileDialog::DontUseNativeDialog);
    return !path.isEmpty() &&
           saveAssemblyFileAs(QUrl::fromLocalFile(path), source);
}

void EmulatorBridge::newAssemblySource(const QString &source)
{
    assemblyFilePath_.clear();
    assemblySource_ = source;
    diagnostics_.clear();
    statusText_ = QStringLiteral("New unsaved assembly source.");
    refreshState();
}

bool EmulatorBridge::assembleAndLoad(const QString &source)
{
    if (assemblyFilePath_.isEmpty())
    {
        statusText_ = QStringLiteral("Save the .asm file first so its .aex can be saved beside it.");
        refreshState();
        return false;
    }
    if (!saveAssemblyFile(source))
    {
        return false;
    }

    diagnostics_.clear();
    aether::asmbl::AssembleOptions options{};
    const auto result = aether::asmbl::assemble_source(
        source.toUtf8().toStdString(),
        QFileInfo(assemblyFilePath_).fileName().toStdString(),
        options);

    for (const auto &diagnostic : result.diagnostics)
    {
        QVariantMap item;
        item.insert(QStringLiteral("file"), QString::fromStdString(diagnostic.file));
        item.insert(QStringLiteral("line"), static_cast<qulonglong>(diagnostic.line));
        item.insert(QStringLiteral("column"), static_cast<qulonglong>(diagnostic.column));
        item.insert(QStringLiteral("message"), QString::fromStdString(diagnostic.message));
        diagnostics_.push_back(item);
    }

    if (!result.ok())
    {
        statusText_ = QStringLiteral("Assembly failed with %1 diagnostic(s).")
                          .arg(diagnostics_.size());
        refreshState();
        return false;
    }

    const QString executablePath = executablePathForAssembly();
    const auto &image = result.aex_image.bytes;
    const QByteArray imageData(
        reinterpret_cast<const char *>(image.data()),
        static_cast<qsizetype>(image.size()));
    QString error;
    if (!writeFileAtomically(executablePath, imageData, error))
    {
        statusText_ = QStringLiteral("Could not save executable %1: %2")
                          .arg(QFileInfo(executablePath).fileName(), error);
        refreshState();
        return false;
    }

    memory_.reset();
    if (!memory_.load_bytes(options.load_address, result.code.data(), result.code.size()))
    {
        statusText_ = QStringLiteral("Failed to load assembled bytes into memory.");
        programLoaded_ = false;
        refreshState();
        return false;
    }

    entryPoint_ = options.entry_point;
    programLoaded_ = true;
    cpu_.reset();
    cpu_.state().pc = entryPoint_;
    statusText_ = QStringLiteral("Saved %1 and loaded %2 byte(s) at %3.")
                      .arg(QFileInfo(executablePath).fileName())
                      .arg(result.code.size())
                      .arg(formatHex16(entryPoint_));
    refreshState();
    return true;
}

bool EmulatorBridge::writeFileAtomically(const QString &path,
                                         const QByteArray &contents,
                                         QString &error) const
{
    QSaveFile file(path);
    if (!file.open(QIODevice::WriteOnly))
    {
        error = file.errorString();
        return false;
    }

    if (file.write(contents) != contents.size())
    {
        error = file.errorString();
        file.cancelWriting();
        return false;
    }
    if (!file.commit())
    {
        error = file.errorString();
        return false;
    }
    return true;
}

QString EmulatorBridge::executablePathForAssembly() const
{
    const QFileInfo sourceInfo(assemblyFilePath_);
    return sourceInfo.dir().filePath(sourceInfo.completeBaseName() + QStringLiteral(".aex"));
}

bool EmulatorBridge::loadAexFile(const QUrl &fileUrl)
{
    diagnostics_.clear();
    const QString path = fileUrl.isLocalFile() ? fileUrl.toLocalFile() : fileUrl.toString();
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly))
    {
        statusText_ = QStringLiteral("Could not open .aex file: %1").arg(path);
        refreshState();
        return false;
    }

    const QByteArray raw = file.readAll();
    memory_.reset();
    const auto *bytes = reinterpret_cast<const std::uint8_t *>(raw.constData());
    const auto result = aether::aex::load_aex_bytes(
        bytes, static_cast<std::size_t>(raw.size()), memory_);
    if (!result.ok())
    {
        statusText_ = QStringLiteral("Invalid .aex image: %1")
                          .arg(QString::fromStdString(result.error));
        programLoaded_ = false;
        refreshState();
        return false;
    }

    entryPoint_ = result.header.entry_point;
    programLoaded_ = true;
    cpu_.reset();
    cpu_.state().pc = entryPoint_;
    statusText_ = QStringLiteral("Loaded %1 (%2 byte(s), entry %3).")
                      .arg(QFileInfo(path).fileName())
                      .arg(result.header.code_size)
                      .arg(formatHex16(entryPoint_));
    refreshState();
    return true;
}

bool EmulatorBridge::openAexFileDialog()
{
    const QString initialDirectory = assemblyFilePath_.isEmpty()
        ? QDir::homePath()
        : QFileInfo(assemblyFilePath_).absolutePath();
    const QString path = QFileDialog::getOpenFileName(
        nullptr,
        QStringLiteral("Open AETHER-16 executable"),
        initialDirectory,
        QStringLiteral("Aether executable (*.aex);;All files (*)"),
        nullptr,
        QFileDialog::DontUseNativeDialog);
    return !path.isEmpty() && loadAexFile(QUrl::fromLocalFile(path));
}

bool EmulatorBridge::stepInstruction()
{
    if (!programLoaded_)
    {
        statusText_ = QStringLiteral("No program loaded — click Assemble & Load first.");
        refreshState();
        return false;
    }

    const auto result = cpu_.step();
    if (!result.ok())
    {
        statusText_ = QStringLiteral("Execution fault at %1.")
                          .arg(formatHex16(result.state.pc));
        refreshState();
        return false;
    }

    statusText_ = result.halted()
        ? QStringLiteral("Halted at %1 after %2 cycle(s).")
              .arg(formatHex16(result.state.pc))
              .arg(static_cast<qulonglong>(result.state.cycles))
        : QStringLiteral("Stepped -> PC %1 | IR: %2")
              .arg(formatHex16(result.state.pc))
              .arg(formatDecodedIr(result.state.ir));
    refreshState();
    return true;
}

bool EmulatorBridge::runProgram(int maxSteps)
{
    if (!programLoaded_)
    {
        statusText_ = QStringLiteral("No program loaded — click Assemble & Load first.");
        refreshState();
        return false;
    }

    const int budget = std::max(1, maxSteps);
    for (int step = 0; step < budget; ++step)
    {
        const auto result = cpu_.step();
        if (!result.ok())
        {
            statusText_ = QStringLiteral("Execution fault at %1 after %2 step(s).")
                              .arg(formatHex16(result.state.pc))
                              .arg(step + 1);
            refreshState();
            return false;
        }
        if (result.halted())
        {
            statusText_ = QStringLiteral("Program halted after %1 step(s) (%2 cycle(s)).")
                              .arg(step + 1)
                              .arg(static_cast<qulonglong>(result.state.cycles));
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
        cpu_.state().pc = entryPoint_;
    }
    statusText_ = QStringLiteral("CPU reset to entry %1.").arg(formatHex16(cpu_.state().pc));
    refreshState();
}

void EmulatorBridge::resetAll()
{
    memory_.reset();
    cpu_.reset();
    diagnostics_.clear();
    entryPoint_ = aether::memory::kFlashStart;
    programLoaded_ = false;
    statusText_ = QStringLiteral("Ready — write or pick a sample program and click Assemble & Load.");
    refreshState();
}

QString EmulatorBridge::readMemoryHex(int startAddress, int length) const
{
    if (length <= 0)
    {
        return {};
    }

    const int start = std::clamp(
        startAddress, 0, static_cast<int>(aether::memory::kMemorySize - 1));
    const int available = static_cast<int>(aether::memory::kMemorySize) - start;
    const int count = std::min(length, available);

    std::ostringstream stream;
    for (int offset = 0; offset < count; ++offset)
    {
        if (offset > 0)
        {
            stream << (offset % 16 == 0 ? '\n' : ' ');
        }
        if (offset % 16 == 0)
        {
            stream << "0x" << std::hex << std::uppercase << std::setw(4)
                   << std::setfill('0') << static_cast<unsigned>(start + offset) << ": ";
        }

        const auto address = static_cast<std::uint16_t>(start + offset);
        const auto value = memory_.read8(address).value;
        stream << std::hex << std::uppercase << std::setw(2) << std::setfill('0')
               << static_cast<unsigned>(value);
    }
    return QString::fromStdString(stream.str());
}

bool EmulatorBridge::writeRamByte(int address, int value)
{
    if (address < aether::memory::kRamStart || address > aether::memory::kRamEnd)
    {
        statusText_ = QStringLiteral("Address must be in RAM (0x8000–0xEFFF).");
        refreshState();
        return false;
    }
    if (value < 0 || value > 0xFF)
    {
        statusText_ = QStringLiteral("Byte value must be between 0 and 255 (0x00–0xFF).");
        refreshState();
        return false;
    }

    const auto fault = memory_.write8(
        static_cast<std::uint16_t>(address), static_cast<std::uint8_t>(value));
    if (!fault.ok())
    {
        statusText_ = QStringLiteral("RAM write failed at %1.").arg(formatHex16(
            static_cast<std::uint16_t>(address)));
        refreshState();
        return false;
    }

    statusText_ = QStringLiteral("Wrote %1 to %2.")
                      .arg(formatHex8(static_cast<std::uint8_t>(value)))
                      .arg(formatHex16(static_cast<std::uint16_t>(address)));
    refreshState();
    return true;
}

void EmulatorBridge::refreshState()
{
    emit stateChanged();
}
