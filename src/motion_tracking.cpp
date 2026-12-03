#include "motion_tracking.h"

#include "video_export.h"

#include <QFileInfo>
#include <QPair>

#include <cmath>

#ifdef Q_OS_WIN
#include <qt_windows.h>
#endif

namespace {
constexpr int sampleDimension = 320;
constexpr int sampleIntervalMs = 83;
constexpr int maximumFrames = 1800;
constexpr int maximumSamples = 240;
constexpr int patchRadius = 8;
constexpr int patchSize = 2 * patchRadius + 1;
constexpr int allowedMisses = 2;
constexpr double minimumConfidence = .61;

QPoint clampPoint(QPoint point, const QSize& frameSize)
{
    return {qBound(patchRadius, point.x(), frameSize.width() - 1 - patchRadius),
        qBound(patchRadius, point.y(), frameSize.height() - 1 - patchRadius)};
}

QPointF normalized(QPoint point, const QSize& frameSize)
{
    return {point.x() / double(frameSize.width() - 1), point.y() / double(frameSize.height() - 1)};
}

QString seconds(qint64 milliseconds)
{
    return QString::number(milliseconds / 1000.0, 'f', 3);
}

QString decimal(double value)
{
    return QString::number(value, 'f', 8);
}

QStringList decodeArguments(const EditClip& clip, const QString& source, const QSize& size,
                            qint64 interval, int frameCount)
{
    QStringList filters;
    if (clip.cropLeft > 0 || clip.cropRight > 0 || clip.cropTop > 0 || clip.cropBottom > 0) {
        filters << QStringLiteral("crop=w='max(2,iw*%1)':h='max(2,ih*%2)':x='iw*%3':y='ih*%4':exact=1")
            .arg(decimal(1 - clip.cropLeft - clip.cropRight), decimal(1 - clip.cropTop - clip.cropBottom),
                 decimal(clip.cropLeft), decimal(clip.cropTop));
    }
    filters << QStringLiteral("scale=%1:%2:force_original_aspect_ratio=decrease:"
                              "force_divisible_by=2:reset_sar=1").arg(size.width()).arg(size.height())
            << QStringLiteral("pad=%1:%2:(ow-iw)/2:(oh-ih)/2:black").arg(size.width()).arg(size.height())
            << QStringLiteral("setpts=(PTS-STARTPTS)/%1").arg(decimal(clip.speed))
            << QStringLiteral("fps=1000/%1:start_time=0:eof_action=pass").arg(interval);

    return {"-hide_banner", "-loglevel", "error", "-nostdin", "-ss", seconds(clip.startMs),
        "-t", seconds(clip.endMs - clip.startMs), "-i", source, "-map", "0:V:0",
        "-an", "-sn", "-dn", "-vf", filters.join(','), "-frames:v", QString::number(frameCount),
        "-c:v", "rawvideo", "-threads:v", "1", "-pix_fmt", "gray", "-f", "rawvideo", "pipe:1"};
}

double correlation(const uchar* frame, int stride, const uchar* patch, QPoint center, int sampleStep)
{
    int count = 0;
    int sourceSum = 0;
    int targetSum = 0;
    int sourceSquares = 0;
    int targetSquares = 0;
    int products = 0;
    const auto* origin = frame + (center.y() - patchRadius) * stride + center.x() - patchRadius;
    for (int y = 0; y < patchSize; y += sampleStep) {
        for (int x = 0; x < patchSize; x += sampleStep) {
            const int source = origin[y * stride + x];
            const int target = patch[y * patchSize + x];
            sourceSum += source;
            targetSum += target;
            sourceSquares += source * source;
            targetSquares += target * target;
            products += source * target;
            ++count;
        }
    }

    const double inverseCount = 1.0 / count;
    const double sourceVariance = sourceSquares - sourceSum * inverseCount * sourceSum;
    const double targetVariance = targetSquares - targetSum * inverseCount * targetSum;
    if (qMin(sourceVariance, targetVariance) < count * 16.0)
        return -1;
    return (products - sourceSum * inverseCount * targetSum) / std::sqrt(sourceVariance * targetVariance);
}

void updatePattern(QByteArray& patch, const uchar* frame, int stride, QPoint center, bool initial)
{
    const auto* origin = frame + (center.y() - patchRadius) * stride + center.x() - patchRadius;
    auto* pattern = reinterpret_cast<uchar*>(patch.data());
    for (int y = 0; y < patchSize; ++y) {
        for (int x = 0; x < patchSize; ++x) {
            const int index = y * patchSize + x;
            const int pixel = origin[y * stride + x];
            pattern[index] = uchar(initial ? pixel : (7 * pattern[index] + pixel + 4) / 8);
        }
    }
}

struct Match {
    QPoint point;
    double confidence = -1;
};

Match locate(const uchar* frame, const QSize& frameSize, const QByteArray& pattern,
             QPoint predicted, int radius)
{
    const auto* samples = reinterpret_cast<const uchar*>(pattern.constData());
    const auto first = clampPoint(predicted - QPoint(radius, radius), frameSize);
    const auto last = clampPoint(predicted + QPoint(radius, radius), frameSize);
    const double distanceWeight = .02 / (2.0 * radius * radius);
    Match best{predicted};
    double bestWeight = -2;
    const auto consider = [&](QPoint candidate, int templateStep) {
        const double confidence = correlation(frame, frameSize.width(), samples, candidate, templateStep);
        const QPoint distance = candidate - predicted;
        const double weight = confidence - distanceWeight * QPoint::dotProduct(distance, distance);
        if (weight > bestWeight) {
            best = {candidate, confidence};
            bestWeight = weight;
        }
    };

    constexpr int coarseStep = 3;
    consider(predicted, 2);
    for (int y = first.y(); y <= last.y(); y += coarseStep)
        for (int x = first.x(); x <= last.x(); x += coarseStep)
            consider({x, y}, 2);

    const auto refineFrom = clampPoint(best.point - QPoint(coarseStep, coarseStep), frameSize);
    const auto refineTo = clampPoint(best.point + QPoint(coarseStep, coarseStep), frameSize);
    bestWeight = -2;
    for (int y = refineFrom.y(); y <= refineTo.y(); ++y)
        for (int x = refineFrom.x(); x <= refineTo.x(); ++x)
            consider({x, y}, 1);
    return best;
}

QList<MotionSample> reduceSamples(const QList<MotionSample>& path, const QSize& frameSize)
{
    if (path.size() <= maximumSamples)
        return path;

    // Keep samples where the tracked path strays from the linear keyframe interpolation.
    double tolerance = .65;
    for (;;) {
        QList<bool> keep(path.size(), false);
        const int last = int(path.size()) - 1;
        keep[0] = true;
        keep[last] = true;
        int count = 2;
        QList<QPair<int, int>> ranges{{0, last}};
        while (!ranges.isEmpty() && count <= maximumSamples) {
            const auto [first, end] = ranges.takeLast();
            const auto& a = path.at(first);
            const auto& b = path.at(end);
            const double span = double(b.timeMs - a.timeMs);
            double furthest = tolerance * tolerance;
            int split = -1;
            for (int i = first + 1; i < end; ++i) {
                const auto& sample = path.at(i);
                const auto expected = a.position + (b.position - a.position) * ((sample.timeMs - a.timeMs) / span);
                const auto offset = sample.position - expected;
                const QPointF pixels{offset.x() * frameSize.width(), offset.y() * frameSize.height()};
                const double error = QPointF::dotProduct(pixels, pixels);
                if (error > furthest) {
                    furthest = error;
                    split = i;
                }
            }
            if (split >= 0) {
                keep[split] = true;
                ++count;
                ranges.append({first, split});
                ranges.append({split, end});
            }
        }
        if (count <= maximumSamples) {
            QList<MotionSample> reduced;
            reduced.reserve(count);
            for (int i = 0; i <= last; ++i)
                if (keep.at(i))
                    reduced.append(path.at(i));
            return reduced;
        }
        tolerance *= 2;
    }
}
}

MotionTracking::MotionTracking(QObject* parent) : QObject(parent)
{
#ifdef Q_OS_WIN
    process.setCreateProcessArgumentsModifier([](QProcess::CreateProcessArguments* args) {
        args->flags |= CREATE_NO_WINDOW;
    });
#endif
    connect(&process, &QProcess::readyReadStandardOutput, this, &MotionTracking::readFrames);
    connect(&process, &QProcess::readyReadStandardError, this, &MotionTracking::readErrors);
    connect(&process, &QProcess::finished, this, &MotionTracking::processFinished);
    connect(&process, &QProcess::errorOccurred, this, [this](QProcess::ProcessError error) {
        if (error == QProcess::FailedToStart)
            finish(false, tr("Could not start the motion tracker. %1").arg(process.errorString()));
    });
}

MotionTracking::~MotionTracking()
{
    process.disconnect(this);
    if (process.state() != QProcess::NotRunning) {
        process.kill();
        process.waitForFinished();
    }
}

bool MotionTracking::isAvailable()
{
    return !VideoExport::ffmpegExecutable().isEmpty();
}

bool MotionTracking::isRunning() const
{
    return running;
}

void MotionTracking::start(const EditClip& reference, const QPointF& anchor, const QSize& canvas)
{
    if (running)
        return;
    const QFileInfo source(reference.path);
    const auto executable = VideoExport::ffmpegExecutable();
    if (executable.isEmpty() || !source.isFile() || !source.isReadable() || reference.track < 0
        || reference.startMs < 0 || reference.endMs <= reference.startMs
        || !std::isfinite(reference.speed) || reference.speed < .25 || reference.speed > 4.0) {
        emit finished(false, {}, tr("Choose a source video clip with a valid trim to track."));
        return;
    }
    if (!canvas.isValid() || canvas.isEmpty() || !std::isfinite(anchor.x()) || !std::isfinite(anchor.y())
        || anchor.x() < 0 || anchor.x() > 1 || anchor.y() < 0 || anchor.y() > 1) {
        emit finished(false, {}, tr("Choose a tracking point inside the picture."));
        return;
    }

    const auto scaled = canvas.scaled(sampleDimension, sampleDimension, Qt::KeepAspectRatio);
    frameSize = {scaled.width() & ~1, scaled.height() & ~1};
    center = {qRound(anchor.x() * (frameSize.width() - 1)), qRound(anchor.y() * (frameSize.height() - 1))};
    if (frameSize.width() < patchSize || frameSize.height() < patchSize || clampPoint(center, frameSize) != center) {
        emit finished(false, {}, tr("Choose a point a little farther from the edges of the picture."));
        return;
    }

    const auto duration = reference.durationMs();
    frameInterval = qMax<qint64>(sampleIntervalMs, (duration + maximumFrames - 1) / maximumFrames);
    expectedFrames = int((duration + frameInterval - 1) / frameInterval);
    if (expectedFrames < 2) {
        emit finished(false, {}, tr("The edited clip is too short to track."));
        return;
    }
    velocity = {};
    frameCount = 0;
    missed = 0;
    progress = 0;
    stop = Stop::None;
    pendingFrames.clear();
    errors.clear();
    pattern = QByteArray(patchSize * patchSize, '\0');
    path.clear();
    path.reserve(expectedFrames);
    running = true;
    process.start(executable, decodeArguments(reference, source.absoluteFilePath(), frameSize,
                                               frameInterval, expectedFrames));
    emit progressChanged(0);
}

void MotionTracking::cancel()
{
    if (!running)
        return;
    stop = Stop::Cancelled;
    process.kill();
}

void MotionTracking::readFrames()
{
    const auto data = process.readAllStandardOutput();
    if (!running || stop != Stop::None)
        return;
    pendingFrames.append(data);
    const qsizetype stride = frameSize.width() * frameSize.height();
    qsizetype consumed = 0;
    while (stop == Stop::None && pendingFrames.size() - consumed >= stride && frameCount < expectedFrames) {
        const auto* frame = reinterpret_cast<const uchar*>(pendingFrames.constData() + consumed);
        processFrame(frame);
        consumed += stride;
    }
    pendingFrames.remove(0, consumed);
}

void MotionTracking::readErrors()
{
    errors.append(process.readAllStandardError());
    if (errors.size() > 4096)
        errors.remove(0, errors.size() - 4096);
}

void MotionTracking::processFrame(const uchar* frame)
{
    const auto time = frameCount * frameInterval;
    ++frameCount;
    if (frameCount == 1) {
        updatePattern(pattern, frame, frameSize.width(), center, true);
        if (correlation(frame, frameSize.width(), reinterpret_cast<const uchar*>(pattern.constData()), center, 1) < 0) {
            stop = Stop::NoTexture;
            process.kill();
            return;
        }
        path.append({time, normalized(center, frameSize)});
        return;
    }

    const QPoint predicted = clampPoint(center + velocity * (missed + 1), frameSize);
    const int radius = qMin(44, qMax(frameSize.width(), frameSize.height()) / 9 + 6 * missed);
    const auto match = locate(frame, frameSize, pattern, predicted, radius);
    if (match.confidence < minimumConfidence) {
        if (++missed > allowedMisses) {
            stop = Stop::Lost;
            process.kill();
        }
        return;
    }

    velocity = (match.point - center) / (missed + 1);
    center = match.point;
    missed = 0;
    path.append({time, normalized(center, frameSize)});
    if (match.confidence >= .83)
        updatePattern(pattern, frame, frameSize.width(), center, false);
    const int percent = qMin(99, (100 * frameCount) / expectedFrames);
    if (percent > progress) {
        progress = percent;
        emit progressChanged(percent);
    }
}

void MotionTracking::processFinished(int code, QProcess::ExitStatus status)
{
    readFrames();
    readErrors();
    if (stop == Stop::Cancelled) {
        finish(false, tr("Motion tracking cancelled."));
    } else if (stop == Stop::NoTexture) {
        finish(false, tr("The tracking point needs more texture. Choose a visible corner or a detailed feature."));
    } else if (stop == Stop::Lost && path.size() >= 2) {
        finish(true, tr("The point left view or lost detail. The track ends at the last reliable position."));
    } else if (stop == Stop::Lost || (code == 0 && path.size() < 2)) {
        finish(false, tr("Could not follow the point through enough frames. Try a different feature."));
    } else if (status != QProcess::NormalExit || code != 0) {
        const auto detail = QString::fromUtf8(errors).trimmed();
        finish(false, detail.isEmpty() ? tr("Could not decode this video for motion tracking.")
                                       : tr("Could not decode this video for motion tracking.\n%1").arg(detail));
    } else if (missed > 0) {
        finish(true, tr("The point lost detail near the clip end. The track ends at the last reliable position."));
    } else {
        finish(true, {});
    }
}

void MotionTracking::finish(bool success, const QString& detail)
{
    if (!running)
        return;
    running = false;
    const auto samples = success ? reduceSamples(path, frameSize) : QList<MotionSample>{};
    path.clear();
    pendingFrames.clear();
    errors.clear();
    if (success)
        emit progressChanged(100);
    emit finished(success, samples, detail);
}
