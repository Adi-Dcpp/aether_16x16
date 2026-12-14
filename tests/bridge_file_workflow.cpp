#include "emulator_bridge.hpp"

#include "aether/aex.hpp"
#include "aether/memory.hpp"

#include <QCoreApplication>
#include <QDebug>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QTemporaryDir>
#include <QUrl>

namespace
{
    int fail(const QString &message)
    {
        qCritical().noquote() << message;
        return 1;
    }

}

int main(int argc, char *argv[])
{
    QCoreApplication app(argc, argv);
    QTemporaryDir directory;
    if (!directory.isValid())
    {
        return fail(QStringLiteral("Could not create a temporary directory."));
    }

    const QString sourcePath = directory.filePath(QStringLiteral("nested/demo.asm"));
    if (!QDir().mkpath(QFileInfo(sourcePath).absolutePath()))
    {
        return fail(QStringLiteral("Could not create the source directory."));
    }

    const QString source = QStringLiteral("MOV R0, 7\nHALT\n");
    EmulatorBridge bridge;
    if (!bridge.saveAssemblyFileAs(QUrl::fromLocalFile(sourcePath), source))
    {
        return fail(bridge.statusText());
    }
    if (bridge.assemblyFilePath() != QFileInfo(sourcePath).absoluteFilePath())
    {
        return fail(QStringLiteral("Save As did not retain the selected source path."));
    }

    if (!bridge.openAssemblyFile(QUrl::fromLocalFile(sourcePath)) ||
        bridge.assemblySource() != source)
    {
        return fail(bridge.statusText());
    }
    if (!bridge.assembleAndLoad(bridge.assemblySource()))
    {
        return fail(bridge.statusText());
    }

    const QString executablePath = directory.filePath(QStringLiteral("nested/demo.aex"));
    if (!QFileInfo::exists(executablePath) ||
        QFileInfo(executablePath).absolutePath() != QFileInfo(sourcePath).absolutePath())
    {
        return fail(QStringLiteral("The .aex was not saved beside the .asm source."));
    }

    aether::memory::Memory memory;
    const auto loaded = aether::aex::load_aex_file(executablePath.toStdString(), memory);
    if (!loaded.ok())
    {
        return fail(QString::fromStdString(loaded.error));
    }

    return 0;
}
