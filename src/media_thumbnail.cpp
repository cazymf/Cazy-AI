#include "media_thumbnail.h"
#include "frame_reader.h"
#include "media_types.h"
#include "video_export.h"

#include <QDir>
#include <QFileInfo>
#include <QImageReader>
#include <QProcess>
#ifdef Q_OS_WIN
#include <shobjidl.h>
#endif

bool isThumbnailMedia(const QString& path)
{
    static const QStringList video{"mp4","mov","mkv","avi","m4v","webm","mts","m2ts","mpeg","mpg","wmv","ts","flv","ogv"};
    return isStillImage(path) || video.contains(QFileInfo(path).suffix().toLower());
}

namespace {
#ifdef Q_OS_WIN
QImage shellPreview(const QString& path, const QSize& size, bool cachedOnly)
{
    const HRESULT init = CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
    IShellItemImageFactory* factory = nullptr;
    const auto native = QDir::toNativeSeparators(path).toStdWString();
    QImage result;
    if (SUCCEEDED(SHCreateItemFromParsingName(native.c_str(), nullptr, IID_PPV_ARGS(&factory)))) {
        HBITMAP bitmap = nullptr;
        SIIGBF flags = SIIGBF_THUMBNAILONLY;
        if (cachedOnly) flags = SIIGBF(flags | SIIGBF_INCACHEONLY);
        if (SUCCEEDED(factory->GetImage({size.width(), size.height()}, flags, &bitmap)) && bitmap) {
            result = QImage::fromHBITMAP(bitmap);
            DeleteObject(bitmap);
        }
        factory->Release();
    }
    if (SUCCEEDED(init)) CoUninitialize();
    return result;
}
#endif

QImage externalPoster(const QString& path, QSize size)
{
    const auto tool = VideoExport::ffmpegExecutable();
    if (tool.isEmpty()) return {};
    QProcess process;
#ifdef Q_OS_WIN
    process.setCreateProcessArgumentsModifier([](QProcess::CreateProcessArguments* args) {
        args->flags |= CREATE_NO_WINDOW | BELOW_NORMAL_PRIORITY_CLASS;
    });
#endif
    process.setStandardErrorFile(QProcess::nullDevice());
    // The first short batch chooses a representative sample. EOF also
    // flushes a partial batch, so single-picture clips still get a tile.
    process.start(tool, {"-nostdin", "-v", "error", "-protocol_whitelist", "file",
        "-format_whitelist", "mov,mp4,m4a,3gp,3g2,mj2,matroska,webm,avi,asf,mpeg,mpegts,flv,ogg,hevc,h264",
        "-threads", "2", "-i", path, "-map", "0:V:0", "-an", "-sn", "-dn", "-frames:v", "1",
        "-filter_threads", "1", "-vf", QString("scale=%1:%2:force_original_aspect_ratio=decrease,thumbnail=12")
            .arg(size.width()).arg(size.height()), "-threads", "1", "-c:v", "bmp", "-f", "image2pipe", "pipe:1"});
    if (!process.waitForFinished(3500)) {
        process.kill();
        process.waitForFinished(1000);
        return {};
    }
    if (process.exitStatus() != QProcess::NormalExit || process.exitCode()) return {};
    return QImage::fromData(process.readAllStandardOutput(), "BMP");
}
}

QImage mediaThumbnail(const QString& path, const QSize& bounds)
{
    if (bounds.isEmpty() || !isThumbnailMedia(path) || !QFileInfo(path).isFile()) return {};
    const auto size = bounds.boundedTo({1024, 1024});
    if (isStillImage(path)) {
        QImageReader reader(path);
        reader.setAutoTransform(true);
        const auto source = reader.size();
        if (source.isValid())
            reader.setScaledSize(source.scaled(size.boundedTo(source), Qt::KeepAspectRatio));
        return reader.read();
    }
#ifdef Q_OS_WIN
    const auto cached = shellPreview(path, size, true);
    if (!cached.isNull() && (cached.width() >= size.width() * .8 || cached.height() >= size.height() * .8))
        return cached;
#endif
    FrameReader reader;
    auto picture = reader.poster(path, size);
    if (picture.isNull()) picture = externalPoster(path, size);
#ifdef Q_OS_WIN
    if (picture.isNull()) picture = cached.isNull() ? shellPreview(path, size, false) : cached;
#endif
    return picture;
}
