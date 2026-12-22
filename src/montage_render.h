#pragma once
#include <QEventLoop>

static int renderMontagePreview(const QStringList& args)
{
    QFile log(args[3] + ".log");
    log.open(QIODevice::WriteOnly);
    QString error;
    EditProject project;
    if (!EditProject::load(args[2], project, error)) {
        log.write(error.toUtf8());
        return 2;
    }
    const int side = qBound(240, args[4].toInt(), 1080);
    const double ratio = double(side) / qMax(project.canvas.width, project.canvas.height);
    ExportSettings settings;
    settings.canvas = project.canvas;
    settings.width = qMax(2, qRound(project.canvas.width * ratio / 2) * 2);
    settings.height = qMax(2, qRound(project.canvas.height * ratio / 2) * 2);
    settings.fps = project.canvas.fps;
    settings.quality = 19;
    VideoExport renderer;
    QEventLoop loop;
    int result = 1;
    QObject::connect(&renderer, &VideoExport::finished, &loop, [&](bool ok, const QString& message) {
        result = ok ? 0 : 1;
        log.write(message.toUtf8());
        loop.quit();
    });
    renderer.start(project.clips, args[3], settings);
    if (renderer.isRunning()) loop.exec();
    return result;
}
