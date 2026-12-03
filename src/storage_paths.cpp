#include "storage_paths.h"

#include <QCoreApplication>
#include <QDir>
#include <QStandardPaths>

namespace {
QString storageDirectory(const QString& name, QStandardPaths::StandardLocation fallback)
{
    const QDir install(QCoreApplication::applicationDirPath());
    const QDir parent(install.absoluteFilePath(".."));
    if (install.dirName().compare("App", Qt::CaseInsensitive) == 0
        && parent.dirName().compare("CazyAI", Qt::CaseInsensitive) == 0) {
        const auto local = parent.filePath(name);
        if (QDir().mkpath(local))
            return local;
    }
    const auto standard = QStandardPaths::writableLocation(fallback);
    if (!standard.isEmpty())
        QDir().mkpath(standard);
    return standard;
}
}

QString cazyCacheDirectory()
{
    return storageDirectory("Cache", QStandardPaths::CacheLocation);
}

QString cazyProjectsDirectory()
{
    return storageDirectory("Projects", QStandardPaths::MoviesLocation);
}
