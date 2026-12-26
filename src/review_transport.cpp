#include "review_transport.h"

#include <QAudioDevice>
#include <QAudioSink>
#include <QIODevice>
#include <QMediaDevices>
#include <QtConcurrent/QtConcurrentRun>
#include <QVideoFrame>
#include <QVideoFrameFormat>
#include <algorithm>
#include <cmath>
#include <cstring>

namespace {
constexpr qint64 maxBudget = 512LL * 1024 * 1024;
constexpr int stereoBytes = 4;
constexpr int clockRate = 48000;

bool isFresh(const auto& lane)
{
    return std::all_of(lane.blocks.begin(), lane.blocks.end(),
        [](const auto& block) { return block.sources.unchanged(); });
}

// Each row of the planar stream is tightly packed. Qt may pad the destination.
QImage convertFrame(const char* input, int width, int height)
{
    QVideoFrameFormat format(QSize(width, height), QVideoFrameFormat::Format_YUV420P);
    format.setColorSpace(QVideoFrameFormat::ColorSpace_BT601);
    format.setColorRange(QVideoFrameFormat::ColorRange_Video);
    QVideoFrame video(format);
    if (!video.map(QVideoFrame::WriteOnly)) return {};
    for (int i = 0; i < 3; ++i) {
        const auto stride = video.bytesPerLine(i);
        const auto row = i == 0 ? width : width / 2;
        const auto rows = i == 0 ? height : height / 2;
        if (stride < row || !video.bits(i) || video.mappedBytes(i) < rows * stride) {
            video.unmap();
            return {};
        }
        if (stride == row) {
            std::memcpy(video.bits(i), input, rows * row);
        } else {
            for (int y = 0; y < rows; ++y)
                std::memcpy(video.bits(i) + stride*y, input + row*y, row);
        }
        input += rows * row;
    }
    video.unmap();
    return video.toImage();
}
}

ReviewTransport::ReviewTransport(QObject* parent) : QObject(parent)
{
    audio.audio = true;
    timer.setTimerType(Qt::PreciseTimer);
    connect(&timer, &QTimer::timeout, this, &ReviewTransport::tick);
    connect(&video.worker, &VideoExport::finished, this,
        [this](bool ok, const QString& message) { complete(video, ok, message); });
    connect(&audio.worker, &VideoExport::finished, this,
        [this](bool ok, const QString& message) { complete(audio, ok, message); });
}

ReviewTransport::~ReviewTransport()
{
    clear();
    disconnect(&video.worker, nullptr, this, nullptr);
    disconnect(&audio.worker, nullptr, this, nullptr);
}

const ReviewTransport::Block* ReviewTransport::Lane::at(qint64 frame) const
{
    for (const auto& block : blocks)
        if (block.covers(frame)) return &block;
    return nullptr;
}

void ReviewTransport::Lane::reset()
{
    pending = false;
    worker.cancel();
    blocks.clear();
}

qsizetype ReviewTransport::cachedBytes() const
{
    qsizetype bytes = audio.worker.reviewCacheBytes() + startingFrame.sizeInBytes();
    for (const auto* lane : {&video, &audio})
        for (const auto& block : lane->blocks) bytes += block.buffer->data.capacity();
    return bytes;
}

void ReviewTransport::setPictureBudget(qint64 bytes)
{
    const auto limit = qBound(0LL, bytes, maxBudget);
    if (limit == pictureBudget) return;
    clear();
    pictureBudget = limit;
}

qint64 ReviewTransport::heldPosition() const
{
    return lastShown < 0 ? -1 : EditFrameGrid{fps}.time(lastShown);
}

QImage ReviewTransport::cachedPicture(const QList<EditClip>& clips, const ProjectCanvas& canvas,
                                      qint64 position, int stillRate)
{
    // Even at a shared timestamp, 30 and 60 fps may pick different
    // source frames from a 120 fps recording. The sampling interval
    // (and therefore its midpoint) must match, not just the timestamp.
    if (position < 0 || wantPlay || !proxies.isEmpty() || video.blocks.empty()
        || options.canvas != canvas || stillRate != fps) return {};
    const auto frame = EditFrameGrid{fps}.index(position);
    const auto* block = video.at(frame);
    // During a scrub of the same project snapshot this is a pointer
    // comparison. Avoid walking an unbounded edit on every mouse event.
    if (!block || (!edit.isSharedWith(clips) && (clips.size() > 1024 || edit.size() > 1024
            || !VideoExport::samePreviewPictures(edit, clips, true)))
        || !block->sources.unchanged()) return {};
    auto image = decode(frame);
    if (!image.isNull()) ++stats.seekHits;
    return image;
}

QPair<qint64, qint64> ReviewTransport::bufferedRange() const
{
    // The overlap of both queues is playable. A reserved allocation
    // alone is never a promise that the picture or sound exists.
    if (video.blocks.empty() || audio.blocks.empty()) return {};
    const auto begin = qMax(video.blocks.front().first, audio.blocks.front().first);
    const auto endOfLane = [this](const Lane& lane) {
        const auto& last = lane.blocks.back();
        const auto bytes = last.buffer->data.size();
        const auto have = lane.audio ? bytes * fps / (stereoBytes * clockRate) : bytes / last.pictureBytes();
        const auto ready = last.complete ? last.end() : last.first + qMin(last.count, qint64(have));
        // While a complete mix is replacing its opening, the prepared
        // samples in the opening remain playable.
        if (lane.audio && lane.blocks.size() == 2 && last.first == 0)
            return qMax(ready, lane.blocks.front().end());
        return ready;
    };
    const auto end = qMin(endOfLane(video), endOfLane(audio));
    if (end <= begin) return {};
    const auto grid = EditFrameGrid{fps};
    return {grid.time(begin), grid.time(end)};
}

void ReviewTransport::stopClock()
{
    advancing = false;
    device = nullptr;
    if (sink) {
        sink->reset(); // discard queued sound on Space, seek, or replacement
        sink.reset();
    }
    clock.invalidate();
}

void ReviewTransport::pause()
{
    ++generation;
    timer.stop();
    wantPlay = warming = false;
    startingFrame = {};
    stopClock();
}

void ReviewTransport::stopWarming()
{
    if (wantPlay) return;
    pause();
    // Each lane appends at most one unfinished block. A quality change
    // or disabling background work must cancel that prefetch without
    // throwing away the completed, source-checked windows behind it.
    for (auto* lane : {&video, &audio}) {
        if (!lane->pending) continue;
        lane->pending = false;
        lane->blocks.pop_back();
        lane->worker.cancel();
    }
}

void ReviewTransport::clear()
{
    pause();
    video.reset();
    audio.reset();
    audio.worker.clearReviewCache();
    edit.clear();
    proxies.clear();
    lastShown = -1;
}

void ReviewTransport::fail(const QString& message)
{
    const bool foreground = wantPlay;
    clear();
    if (foreground) emit unavailable(message);
}

bool ReviewTransport::cue(const QList<EditClip>& clips, const ExportSettings& settings,
                          const PreviewSources::ProxyOrigins& origins, qint64 position, qint64 end, bool warm)
{
    if ((warm && wantPlay) || clips.isEmpty() || position < 0 || position >= end
        || settings.fps < 1 || settings.fps > 60 || settings.width < 16 || settings.height < 16
        || settings.width > 1280 || settings.height > 1280 || settings.width%2 || settings.height%2)
        return false;
    const auto budgetNeeded = qint64(settings.width) * settings.height * 3 / 2 * settings.fps * 3;
    if (pictureBudget < budgetNeeded) return false;
    const auto ram = CazyRam::usage();
    if (ram.total && ram.used + quint64(pictureBudget) + 128*1024*1024 > CazyRam::limitBytes())
        return false;
    const EditFrameGrid grid{settings.fps};
    const auto stop = grid.index(end);
    if (stop <= grid.index(position)) return false;
    pause();
    // Evaluate independently. Changes to a gain or a caption must not
    // restart a decoder or pitch tracker which is already doing useful work.
    const bool common = !edit.isEmpty() && fps == settings.fps && until == stop && origins == proxies;
    if (!common || settings.canvas != options.canvas || settings.width != options.width
        || settings.height != options.height || !isFresh(video)
        || !VideoExport::samePreviewPictures(edit, clips, true)) video.reset();
    if (!common || settings.masterVolume != options.masterVolume || settings.trackVolumes != options.trackVolumes
        || settings.trackAudioEffects != options.trackAudioEffects || !isFresh(audio)
        || !VideoExport::samePreviewSound(edit, clips)) audio.reset();
    edit = clips;
    options = settings;
    proxies = origins;
    fps = grid.fps;
    until = stop;
    first = grid.index(position);
    // Idle work must not replace a usable tail from a jump to the slow
    // section. On a cold seek, warm from zero only near the start.
    if (warm && onePictureBlock()
        && !video.at(first) && first <= fps / 2) first = 0;
    pressureEdge = 1280;
    easeAfter = 0;
    lastShown = -1;
    // Never let a seek near the end wait behind seconds of unrelated
    // decoding. A short lead is cheaper to finish than to start again.
    if (const auto* b = video.at(first); b && !b->complete
        && first - b->first > b->buffer->data.size() / b->pictureBytes() + fps / 2)
        video.reset();
    for (auto* lane : {&video, &audio})
        if (lane->pending && !lane->at(first)) lane->reset();
    warming = warm;
    wantPlay = !warm;
    if (!warm && enough(first)) ++stats.hits;
    sourceCheck.start();
    preparing.start();
    // Windows may enumerate endpoints on the first query. Overlap that
    // thread-safe lookup with decoding, before starting the sound clock.
    // Check the current endpoint again at play time for hot-plug changes.
    if (!devices.isValid()) devices = QtConcurrent::run([] {
        (void)QMediaDevices::defaultAudioOutput();
    });
    timer.start(warm ? 35 : 4);
    // The player may be called inside an editor event. Deliver callbacks
    // on a later turn, after the caller has finished setting transport state.
    QTimer::singleShot(0, this, [this, request = generation] {
        if (request == generation) tick();
    });
    return true;
}

QSize ReviewTransport::pictureSize(qint64 start, qint64 stop) const
{
    // Plan only this upcoming section. Four consecutive cuts are cheap
    // compared to four decoders and transforms occupying the same frames.
    // Count overlapping frame intervals, not track numbers or project length.
    const EditFrameGrid grid{fps};
    QList<int> changes(stop - start + 1, 0);
    for (const auto& clip : edit) {
        if (clip.track < 0 || clip.isTitle() || clip.timelineStartMs >= grid.time(stop)) continue;
        const auto from = qMax(start, grid.index(clip.timelineStartMs));
        const auto to = qMin(stop, grid.index(clip.timelineEndMs()));
        if (to <= from) continue;
        // Edge glow splits the matte and runs the Canny detector on
        // three colour planes. On detailed material the serial filter at
        // 540p60 can drain its queue even without any other visible layer.
        const int cost = clip.effect == ClipEffect::EdgeGlow ? 4 : 1;
        changes[from - start] += cost;
        changes[to - start] -= cost;
    }
    // The working target is roughly two 540p60 or four 360p60 inputs.
    // Ignore momentary overlaps at a cut. Leave single shots at the
    // requested size except for costly filters or low headroom.
    const QSize full(options.width, options.height);
    const auto fit = [&](int limit) {
        ProjectCanvas canvas = options.canvas;
        canvas.width = full.width();
        canvas.height = full.height();
        return previewDimensions(canvas, limit);
    };
    for (int edge : {1280, 960, 640}) {
        if (edge > pressureEdge) continue;
        const auto size = fit(edge);
        // A distant fourth layer must not soften a single opening shot.
        // Test the actual span of this candidate, since smaller rasters fit
        // more time and can reach a different set of layers.
        const auto length = qMin(stop - start, pictureCapacity(size));
        const auto sustain = qMin(length, qint64(qMax(2, fps / 5)));
        const qint64 rate = qint64(size.width()) * size.height() * fps;
        int active = 0, busy = 0;
        for (int i = 0; i < length; ++i) {
            active += changes[i];
            if (active >= 2 && rate * active > 64000000 && ++busy >= sustain) break;
        }
        if (busy < sustain) return size;
    }
    return fit(426);
}

qint64 ReviewTransport::pictureCapacity(QSize size) const
{
    if (onePictureBlock()) return until;
    const auto bytes = qint64(size.width()) * size.height() * 3 / 2;
    // When many decoders are active, seeking each one at short
    // intervals costs more than retaining a longer low-resolution block.
    const auto seconds = qMax(size.width(), size.height()) <= 640 ? 10 : 5;
    return qMin<qint64>(seconds * fps, pictureBudget / (3 * bytes));
}

// Keep a short contiguous lead at a real cut. Opening the next source,
// and especially preparing a second pitch stretch, can cost more than
// decoding the first pictures. Do not fragment a stack or a short tail.
qint64 ReviewTransport::firstSectionEnd(const Lane& lane, qint64 start, qint64 end) const
{
    if (warming || end - start < 4 * fps) return end;
    if (lane.audio && (first != 0 || until > 12 * fps || !options.trackAudioEffects.isEmpty()
                       || lane.worker.reviewCacheBytes())) return end;
    const EditFrameGrid grid{fps};
    const auto endMs = grid.time(end);
    qint64 firstEnd = start, following = end;
    bool active = false;
    for (const auto& clip : edit) {
        if (clip.timelineStartMs >= endMs) continue;
        if (lane.audio) {
            // Only pitch-stretched clips justify a second mix. A normal
            // music bed spanning the cut stays on the same sample clock.
            if (!options.reviewUsesSound(clip) || (clip.velocity.isEmpty() && clip.speed >= .5))
                continue;
        } else if (clip.track < 0) {
            continue;
        }
        const auto from = grid.index(clip.timelineStartMs);
        if (from > start) {
            following = qMin(following, from);
        } else if (const auto to = grid.index(clip.timelineEndMs()); to > start) {
            if (active) return end;
            active = true;
            firstEnd = to;
        }
    }
    return firstEnd == following && following - start >= 3 * fps && end - following >= fps
        ? following : end;
}

void ReviewTransport::schedule(Lane& lane, qint64 target)
{
    if (lane.worker.isRunning() || target >= until || (!wantPlay && !warming)) return;
    const auto grid = EditFrameGrid{fps};
    const auto* current = lane.at(target);
    if (current && (!current->complete || warming || current->end() >= until)) return;
    // A short soundtrack is cheap to keep in full. Re-using it also
    // avoids a new stretch when seeking back across the most recent edit.
    const qint64 next = current ? current->end() :
        lane.audio && until <= 12 * fps ? 0 : target;
    if (lane.at(next)) return;
    // Rebuild a short mix from zero with the first stretch cached.
    // Cutting the underlying music into independent decoder sessions
    // would lose filter history. The sink offset stays in absolute samples.
    const bool replaceLead = current && lane.audio && until <= 12 * fps && current->first == 0;
    const qint64 start = replaceLead ? 0 : next;
    if (current && lane.audio && start - target > 4 * fps) return;
    // Every rotating block owns at most one third of the picture
    // budget, even if neighbours use a different resolution. Short
    // edits can fit in one piece. Sound always uses the same clock.
    auto out = options;
    qint64 unit = 30 * fps;
    if (!lane.audio) {
        const auto horizon = qMin(until, start + (onePictureBlock() ? until : 10LL * fps));
        const auto raster = pictureSize(start, horizon);
        out.width = raster.width();
        out.height = raster.height();
        unit = pictureCapacity(raster);
    }
    const auto end = qMin(until, start + unit);
    const auto count = (current ? end : firstSectionEnd(lane, start, end)) - start;
    if (count <= 0) return;
    if (!current) lane.blocks.clear();
    while (lane.blocks.size() >= (lane.audio ? 2u : 3u)) {
        if (lane.blocks.front().covers(target)) return;
        lane.blocks.pop_front();
    }
    out.setTimelineRange(grid.time(start), grid.time(start + count));
    auto buffer = std::make_shared<VideoExport::ReviewBuffer>();
    auto inputs = edit;
    // A replaced separate WAV must invalidate the soundtrack, without
    // evicting the pictures. Linked pictures carry no embedded sound.
    inputs.removeIf([&](const EditClip& c) {
        return lane.audio ? !options.reviewUsesSound(c) : c.track < 0;
    });
    auto stamps = PreviewSources::capture(inputs, {}, grid.time(start), grid.time(start + count), fps, proxies);
    lane.blocks.push_back({start, count, buffer, std::move(stamps), {out.width, out.height}});
    lane.pending = true;
    if (lane.audio) ++stats.audioStarts;
    else {
        pictureWork.start();
        ++stats.videoStarts;
    }
    lane.worker.startReview(edit, out, lane.audio ? VideoExport::ReviewTrack::Sound :
        VideoExport::ReviewTrack::Picture, buffer);
}

void ReviewTransport::complete(Lane& lane, bool ok, const QString& reason)
{
    if (!lane.pending) return;
    lane.pending = false;
    if (!ok || !lane.blocks.back().sources.unchanged()) {
        fail(ok ? tr("The source changed during preview.") : reason);
        return;
    }
    auto& block = lane.blocks.back();
    block.complete = true;
    if (lane.audio && block.first == 0 && lane.blocks.size() == 2)
        lane.blocks.pop_front();
    if (!lane.audio && advancing && block.end() < until && block.count >= fps) {
        // A draining queue needs help before a missing picture. Do
        // not change the already playing section or move the audio clock.
        // Restore detail one step at a time, only after sustained headroom.
        const auto lead = block.end() - lastShown;
        const auto rate = double(pictureWork.elapsed()) * fps / (1000. * block.count);
        const auto edge = qMax(block.raster.width(), block.raster.height());
        if (rate > .82 && lead < fps) {
            pressureEdge = qMin(pressureEdge, edge > 960 ? 960 : edge > 640 ? 640 : 426);
            easeAfter = block.end() + 6 * fps;
        } else if (block.end() >= easeAfter && lead >= 2 * fps && rate < .68 && pressureEdge < 1280) {
            pressureEdge = pressureEdge < 640 ? 640 : pressureEdge < 960 ? 960 : 1280;
            easeAfter = block.end() + 6 * fps;
        }
    }
    if (warming && !video.pending && !audio.pending && video.at(first) && audio.at(first)) {
        warming = false;
        timer.stop();
    }
}

bool ReviewTransport::enough(qint64 frame) const
{
    // A warm block can end a single picture after the requested seek.
    // Count a continuous lead across both queues. Only the timeline end
    // can shorten it. Even the smallest budget holds one second per block.
    const auto through = qMin(until, frame + qMin(fps, qMax(3, fps / 6)));
    for (const auto* lane : {&video, &audio}) {
        for (auto cursor = frame; cursor < through;) {
            const auto* block = lane->at(cursor);
            if (!block) return false;
            cursor = qMin(through, block->end());
            const auto count = cursor - block->first;
            const auto bytes = lane->audio ? samples(count) * stereoBytes : count * block->pictureBytes();
            if (block->buffer->data.size() < bytes) return false;
        }
    }
    return through > frame;
}

QImage ReviewTransport::decode(qint64 frame) const
{
    const auto* block = video.at(frame);
    if (!block || frame < 0) return {};
    const auto& pixels = *block->buffer;
    const auto bytes = block->pictureBytes();
    const auto offset = (frame - block->first) * bytes;
    if (offset + bytes > pixels.data.size()) return {};
    return convertFrame(pixels.data.constData() + offset, block->raster.width(), block->raster.height());
}

void ReviewTransport::present(qint64 frame, const QImage& image)
{
    if (lastShown >= 0 && frame > lastShown + 1) stats.skipped += frame - lastShown - 1;
    ++stats.shown;
    lastShown = frame;
    emit picture(image, heldPosition(), fps);
}

void ReviewTransport::startClock()
{
    // A short push queue keeps Pause responsive and avoids doing CPU work
    // on the system audio callback. There is never a player per source.
    written = 0;
    const auto output = QMediaDevices::defaultAudioOutput();
    if (!output.isNull()) {
        QAudioFormat format;
        format.setSampleRate(clockRate);
        format.setChannelCount(2);
        format.setSampleFormat(QAudioFormat::Int16);
        sink = std::make_unique<QAudioSink>(output, format);
        sink->setBufferSize(80 * (clockRate / 1000) * stereoBytes);
        if (muted) sink->setVolume(0.f);
        device = sink->start();
        if (!device || sink->state() == QtAudio::StoppedState) {
            fail(tr("The audio device cannot play this format."));
            return;
        }
    }
    advancing = true;
    clock.start();
    if (!device) emit audioWarning(tr("No audio output is available. Playing picture only."));
    if (advancing) pump();
}

void ReviewTransport::pump()
{
    if (!device || !advancing) return;
    if (sink->state() == QtAudio::StoppedState) {
        fail(tr("The preview audio device stopped."));
        return;
    }
    // The Windows resampler rejects repeated sub-period writes even if the
    // sink advertises a few free bytes. Submit whole 10 ms periods except
    // for a short device buffer, an exact block boundary or the final tail.
    const auto period = qBound(1LL, qint64(sink->bufferSize()) / stereoBytes, clockRate / 100LL) * stereoBytes;
    const auto cap = qMin(samples(until - first) * stereoBytes,
        ((clock.nsecsElapsed() / 1000 + 85000) * clockRate / 1000000) * stereoBytes);
    const auto canWrite = qMin<qint64>(sink->bytesFree(), cap - written);
    if (canWrite < stereoBytes) return;
    for (const auto& block : audio.blocks) {
        const auto offset = written - samples(block.first - first) * stereoBytes;
        const auto& pcm = block.buffer->data;
        if (offset < 0 || offset >= pcm.size()) continue;
        const auto left = samples(block.count) * stereoBytes - offset;
        const auto available = qMin(canWrite, pcm.size() - offset);
        const auto bytes = available >= left ? left : available / period * period;
        if (bytes <= 0) return;
        const char* source = pcm.constData() + offset;
        const auto sent = device->write(source, bytes);
        if (sent < 0 || sent % stereoBytes) {
            fail(tr("Could not submit preview audio."));
            return;
        }
        written += sent;
        int largest = 0;
        for (qint64 i = 0; i < sent; i += 2) {
            qint16 sample;
            std::memcpy(&sample, source + i, 2);
            largest = qMax(largest, std::abs(int(sample)));
        }
        if (sent) emit soundPeak(largest / 32768.f);
        return;
    }
}

void ReviewTransport::tick()
{
    if (!wantPlay && !warming) return;
    const auto token = generation;
    if (sourceCheck.elapsed() >= 250) {
        sourceCheck.restart();
        if (!isFresh(video) || !isFresh(audio)) {
            fail(tr("The media changed. Loading a new preview."));
            return;
        }
    }
    const qint64 target = lastShown < 0 ? first : lastShown;
    schedule(video, target);
    if (token != generation) return;
    schedule(audio, target);
    if (token != generation) return;
    if (!wantPlay) {
        if (!video.pending && !audio.pending && video.at(first) && audio.at(first)) {
            warming = false;
            timer.stop();
        }
        return;
    }
    if (!advancing) {
        if (!devices.isFinished() || !enough(first)) {
            if (preparing.elapsed() > 8000) {
                fail(tr("Preview needs more preparation."));
                return;
            }
            // A seek followed immediately by Play cancels the paused
            // request. Show the new composited frame as soon as possible
            // without starting audio or advancing the transport clock.
            if (startingFrame.isNull()) {
                const auto ready = decode(first);
                if (!ready.isNull() && isFresh(video)) {
                    startingFrame = ready;
                    emit startingPicture(ready, EditFrameGrid{fps}.time(first), fps);
                }
            }
            return;
        }
        // The first conversion can initialise the platform colour converter.
        // Do it before sound starts so this cost cannot eat the first poses.
        if (!startingFrame.isNull() && !isFresh(video)) {
            fail(tr("The media changed. Loading a new preview."));
            return;
        }
        const auto image = startingFrame.isNull() ? decode(first) : startingFrame;
        startingFrame = {};
        if (image.isNull()) {
            fail(tr("The first preview picture was unavailable."));
            return;
        }
        startClock();
        if (token == generation && advancing) present(first, image);
        return;
    }
    pump();
    if (generation != token) return;
    // Never accumulate a rounded frame duration. Cap wall time to the
    // sound actually accepted by the output device on a late callback.
    qint64 us = clock.nsecsElapsed() / 1000;
    if (sink) {
        const auto delivered = written / stereoBytes * 1000000 / clockRate;
        const auto played = sink->processedUSecs();
        if (us > delivered + 75000 && written < samples(until - first) * stereoBytes) {
            ++stats.underruns;
            fail(tr("The mix could not keep up with playback."));
            return;
        }
        if (played > 0) us = qMin(us, played + 15000);
        if (clock.elapsed() * 1000 > us + 500000) {
            fail(tr("The audio clock stopped advancing."));
            return;
        }
    }
    const auto frame = first + us * fps / 1000000;
    if (frame >= until) {
        pause();
        emit ended();
        return;
    }
    if (lastShown == frame) return;
    const auto image = decode(frame);
    if (image.isNull()) {
        ++stats.underruns;
        fail(tr("The effects need a longer buffer."));
        return;
    }
    present(frame, image);
}
