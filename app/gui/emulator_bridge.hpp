#pragma once

#include "aether/assembler.hpp"
#include "aether/cpu.hpp"
#include "aether/memory.hpp"

#include <QObject>
#include <QByteArray>
#include <QString>
#include <QUrl>
#include <QVariantList>
#include <cstdint>

class EmulatorBridge final : public QObject
{
    Q_OBJECT

    Q_PROPERTY(QString pcHex READ pcHex NOTIFY stateChanged)
    Q_PROPERTY(QString spHex READ spHex NOTIFY stateChanged)
    Q_PROPERTY(QString flagsSummary READ flagsSummary NOTIFY stateChanged)
    Q_PROPERTY(qulonglong cycles READ cycles NOTIFY stateChanged)
    Q_PROPERTY(bool halted READ halted NOTIFY stateChanged)
    Q_PROPERTY(bool hasFault READ hasFault NOTIFY stateChanged)
    Q_PROPERTY(QString statusText READ statusText NOTIFY stateChanged)
    Q_PROPERTY(QString assemblyFilePath READ assemblyFilePath NOTIFY stateChanged)
    Q_PROPERTY(QString assemblySource READ assemblySource NOTIFY stateChanged)
    Q_PROPERTY(QVariantList diagnostics READ diagnostics NOTIFY stateChanged)
    Q_PROPERTY(QVariantList registers READ registers NOTIFY stateChanged)

public:
    explicit EmulatorBridge(QObject *parent = nullptr);
    ~EmulatorBridge() override = default;

    [[nodiscard]] QString pcHex() const;
    [[nodiscard]] QString spHex() const;
    [[nodiscard]] QString flagsSummary() const;
    [[nodiscard]] qulonglong cycles() const;
    [[nodiscard]] bool halted() const;
    [[nodiscard]] bool hasFault() const;
    [[nodiscard]] QString statusText() const;
    [[nodiscard]] QString assemblyFilePath() const;
    [[nodiscard]] QString assemblySource() const;
    [[nodiscard]] QVariantList diagnostics() const;
    [[nodiscard]] QVariantList registers() const;

    Q_INVOKABLE bool assembleAndLoad(const QString &source);
    Q_INVOKABLE bool openAssemblyFile(const QUrl &fileUrl);
    Q_INVOKABLE bool saveAssemblyFile(const QString &source);
    Q_INVOKABLE bool saveAssemblyFileAs(const QUrl &fileUrl, const QString &source);
    Q_INVOKABLE bool openAssemblyFileDialog();
    Q_INVOKABLE bool saveAssemblyFileDialog(const QString &source);
    Q_INVOKABLE void newAssemblySource(const QString &source);
    Q_INVOKABLE bool loadAexFile(const QUrl &fileUrl);
    Q_INVOKABLE bool openAexFileDialog();
    Q_INVOKABLE bool stepInstruction();
    Q_INVOKABLE bool runProgram(int maxSteps);
    Q_INVOKABLE void resetCpu();
    Q_INVOKABLE void resetAll();
    Q_INVOKABLE QString readMemoryHex(int startAddress, int length) const;
    Q_INVOKABLE bool writeRamByte(int address, int value);

signals:
    void stateChanged();

private:
    void refreshState();
    [[nodiscard]] bool writeFileAtomically(const QString &path,
                                           const QByteArray &contents,
                                           QString &error) const;
    [[nodiscard]] QString executablePathForAssembly() const;

    aether::memory::Memory memory_{};
    aether::cpu::Cpu cpu_{memory_};
    QVariantList diagnostics_{};
    QString statusText_{};
    QString assemblyFilePath_{};
    QString assemblySource_{};
    std::uint16_t entryPoint_ = aether::memory::kFlashStart;
    bool programLoaded_ = false;
};