#include "MediaPipeRuntime.h"

#include <QCoreApplication>
#include <QDir>
#include <QFileInfo>

QString runtimeFolder()
{
    const QDir app(QCoreApplication::applicationDirPath());
#ifdef Q_OS_MACOS
    if (app.dirName() == "MacOS") return app.absoluteFilePath("../Resources/mediapipe");
#endif
    return app.absoluteFilePath("mediapipe");
}

QString pythonExecutable(const QString &root)
{
#ifdef Q_OS_WIN
    const auto bundled = QDir(root).filePath("python/python.exe");
    const auto local = QDir(root).filePath(".venv/Scripts/python.exe");
#else
    const auto bundled = QDir(root).filePath("python/bin/python3.11");
    const auto local = QDir(root).filePath(".venv/bin/python");
#endif
    return QFileInfo(bundled).isExecutable() ? bundled : local;
}
