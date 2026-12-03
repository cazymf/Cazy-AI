#include "storage_paths.h"

#include <QCoreApplication>
#include <QDir>
#include <QFileInfo>

int main(int argc, char** argv)
{
    QCoreApplication app(argc, argv);
    app.setApplicationName("CazyAIStorageTest");
    const auto root = QDir(QDir::cleanPath(QCoreApplication::applicationDirPath() + "/.."));
    const auto cache = cazyCacheDirectory();
    const auto projects = cazyProjectsDirectory();
    if (cache != root.filePath("Cache") || !QFileInfo(cache).isDir())
        return 1;
    if (projects != root.filePath("Projects") || !QFileInfo(projects).isDir())
        return 2;
    return 0;
}
