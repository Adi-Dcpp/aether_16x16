#pragma once

#include "aether/assembler.hpp"
#include "aether/cpu.hpp"
#include "aether/isa.hpp"
#include "aether/memory.hpp"

#include <QObject>
#include <QString>
#include <QUrl>
#include <QVariantList>
#include <QVariantMap>

#include <array>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <unordered_set>
#include <vector>

class EmulatorBridge : public QObject
{
    Q_OBJECT

    Q_PROPERTY(quint16 pc READ pc NOTIFY stateChanged)
    Q_PROPERTY(quint16 sp READ sp NOTIFY stateChanged)
    Q_PROPERTY(quint8 flags READ flags NOTIFY stateChanged)
    Q_PROPERTY(quint16 ir READ ir NOTIFY stateChanged)
    Q_PROPERTY(quint64 cycles READ cycles NOTIFY stateChanged)
    Q_PROPERTY(bool halted READ halted NOTIFY stateChanged)
    Q_PROPERTY(bool faulted READ faulted NOTIFY stateChanged)
    Q_PROPERTY(bool running READ running NOTIFY runningChanged)
    Q_PROPERTY(QString lastError READ lastError NOTIFY errorOccurred)
    Q_PROPERTY(QVariantList registers READ registers NOTIFY stateChanged)
    Q_PROPERTY(QVariantList breakpoints READ breakpoints NOTIFY breakpointsChanged)

public:
    explicit EmulatorBridge(QObject *parent = nullptr);
    ~EmulatoBridge() override = default;

    // State getters for Q_PROPERTY bindings
    [[nodiscard]] quint16 pc() const noexcept;
    [[nodiscard]] quint16 sp() const noexcept;
    [[nodiscard]] quint8 flags() const noexcept;
    [[nodiscard]] quint16 ir() const noexcept;
    [[nodiscard]] quint64 cycles() const noexcept;
    [[nodiscard]] bool halted() const noexcept;
    [[nodiscard]] bool faulted() const noexcept;
    [[nodiscard]] bool running() const noexcept;
    [[nodiscard]] QString lastError() const;
    [[nodiscard]] QVariantList registers() const;
    [[nodiscard]] QVariantList breakpoints() const;

    // Program loading & execution controls
    Q_INVOKABLE bool loadAssemblySource(const QString &source,
                                        const QString &fileName = QStringLiteral("<gui>"),
                                        quint16 loadAddress = aether::memory::kFlashStart,
                                        quint16 entryPoint = aether::memory::kFlashStart);
    Q_INVOKABLE bool loadFile(const QUrl &fileUrlOrPath);
    Q_INVOKABLE void reset();
    Q_INVOKABLE bool stepInstruction();
    Q_INVOKABLE void run();
    Q_INVOKABLE void pause();
    Q_INVOKABLE void runSteps(int maxSteps);

    // Inspection & breakpoint helpers
    Q_INVOKABLE QVariantList readMemory(quint16 startAddress, int byteCount) const;
    Q_INVOKABLE bool writeMemoryByte(quint16 address, quint8 value);
    Q_INVOKABLE void addBreakpoint(quint16 address);
    Q_INVOKABLE void removeBreakpoint(quint16 address);
    Q_INVOKABLE void clearBreakpoints();
    Q_INVOKABLE QVariantList disassemble(quint16 startAddress, int instructionCount) const;

signals:
    void stateChanged();
    void runningChanged(bool running);
    void breakpointsChanged();
    void programLoaded(const QString &sourceLabel, quint16 entryPoint, int codeBytes);
    void errorOccurred(const QString &message);
    void breakpointHit(quint16 address);

private:
    void recordError(const QString &message);
    void setRunning(bool value);
    void syncFaultState(const aether::cpu::StepResult &stepRes);
    [[nodiscard]] bool hasBreakpoint(quint16 address) const noexcept;

    aether::memory::Memory memory_{};
    aether::cpu::Cpu cpu_{memory_};
    std::vector<std::uint8_t> loadedCode_{};
    std::unordered_set<std::uint16_t> breakpoints_{};
    bool running_ = false;
    bool faulted_ = false;
    QString lastError_{};
};