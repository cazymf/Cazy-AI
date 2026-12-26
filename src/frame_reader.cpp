#include "frame_reader.h"
#include "paused_spatial.h"
#include "preview_stamp.h"

#include <QByteArrayView>
#include <QCoreApplication>
#include <QDeadlineTimer>
#include <QDir>
#include <QFileInfo>
#include <QScopeGuard>
#include <QTransform>
#include <algorithm>
#include <cmath>
#include <cstring>

#ifdef CAZY_NATIVE_FRAME_READER
#include <qt_windows.h>
extern "C" {
#include <libavcodec/avcodec.h>
#include <libavfilter/avfilter.h>
#include <libavfilter/buffersink.h>
#include <libavfilter/buffersrc.h>
#include <libavformat/avformat.h>
#include <libavutil/display.h>
#include <libavutil/pixdesc.h>
#include <libswresample/swresample.h>
#include <libswscale/swscale.h>
}

namespace {
// Do not search the working directory or change PATH. Installed tools use
// FFmpeg 8 whereas Qt's own multimedia backend uses FFmpeg 7. If the optional
// libraries aren't present the editor's ordinary preview path stays usable.
struct Symbols {
    bool ready = true;

    template<class Function>
    Function symbol(HMODULE library, const char* name)
    {
        const auto proc = library ? GetProcAddress(library, name) : nullptr;
        if (!proc) ready = false;
        static_assert(sizeof(Function) == sizeof(proc));
        Function function = nullptr;
        std::memcpy(&function, &proc, sizeof(function));
        return function;
    }
};

struct MediaApi : Symbols {
    static HMODULE load(const QString& name)
    {
        const auto file = name + ".dll";
        const auto path = QDir::toNativeSeparators(QCoreApplication::applicationDirPath() + "/tools/ffmpeg/" + file);
        // The Windows loader can reuse a previously loaded dependency by
        // basename. Never mix a plugin's DLLs with the bundled SDK.
        const auto matches = [&](HMODULE module) {
            QString actual(32768, Qt::Uninitialized);
            const auto n = GetModuleFileNameW(module, reinterpret_cast<LPWSTR>(actual.data()), DWORD(actual.size()));
            return n > 0 && n < actual.size() && QStringView(actual).left(n).compare(path, Qt::CaseInsensitive) == 0;
        };
        if (auto* existing = GetModuleHandleW(reinterpret_cast<LPCWSTR>(file.utf16())); existing && !matches(existing))
            return nullptr;
        auto* module = LoadLibraryExW(reinterpret_cast<LPCWSTR>(path.utf16()), nullptr,
                                      LOAD_LIBRARY_SEARCH_DLL_LOAD_DIR | LOAD_LIBRARY_SEARCH_SYSTEM32);
        if (!module || matches(module)) return module;
        FreeLibrary(module);
        return nullptr;
    }
    // Load bundled transitive dependencies first, including the audio
    // runtime used by the decoder even for silent video.
    HMODULE util = load("avutil-60");
    HMODULE resample = util ? load("swresample-6") : nullptr;
    HMODULE codec = resample ? load("avcodec-62") : nullptr;
    HMODULE format = codec ? load("avformat-62") : nullptr;
    HMODULE scale = format ? load("swscale-9") : nullptr;
#define IMPORT_FUNCTION(library, name) decltype(&::name) name = symbol<decltype(&::name)>(library, #name)
    IMPORT_FUNCTION(util, avutil_version);
    IMPORT_FUNCTION(resample, swresample_version);
    IMPORT_FUNCTION(codec, avcodec_version);
    IMPORT_FUNCTION(format, avformat_version);
    IMPORT_FUNCTION(scale, swscale_version);
    IMPORT_FUNCTION(util, av_frame_alloc);
    IMPORT_FUNCTION(util, av_frame_free);
    IMPORT_FUNCTION(util, av_frame_unref);
    IMPORT_FUNCTION(util, av_frame_move_ref);
    IMPORT_FUNCTION(util, av_dict_set);
    IMPORT_FUNCTION(util, av_dict_free);
    IMPORT_FUNCTION(util, av_rescale_q);
    IMPORT_FUNCTION(util, av_display_rotation_get);
    IMPORT_FUNCTION(util, av_pix_fmt_desc_get);
    IMPORT_FUNCTION(codec, avcodec_alloc_context3);
    IMPORT_FUNCTION(codec, avcodec_parameters_to_context);
    IMPORT_FUNCTION(codec, avcodec_free_context);
    IMPORT_FUNCTION(codec, avcodec_find_decoder);
    IMPORT_FUNCTION(codec, avcodec_open2);
    IMPORT_FUNCTION(codec, avcodec_flush_buffers);
    IMPORT_FUNCTION(codec, avcodec_send_packet);
    IMPORT_FUNCTION(codec, avcodec_receive_frame);
    IMPORT_FUNCTION(codec, av_packet_alloc);
    IMPORT_FUNCTION(codec, av_packet_free);
    IMPORT_FUNCTION(codec, av_packet_unref);
    IMPORT_FUNCTION(codec, av_packet_side_data_get);
    IMPORT_FUNCTION(format, avformat_alloc_context);
    IMPORT_FUNCTION(format, avformat_open_input);
    IMPORT_FUNCTION(format, avformat_find_stream_info);
    IMPORT_FUNCTION(format, avformat_close_input);
    IMPORT_FUNCTION(format, av_seek_frame);
    IMPORT_FUNCTION(format, av_index_search_timestamp);
    IMPORT_FUNCTION(format, av_read_frame);
    IMPORT_FUNCTION(scale, sws_getCachedContext);
    IMPORT_FUNCTION(scale, sws_setColorspaceDetails);
    IMPORT_FUNCTION(scale, sws_getCoefficients);
    IMPORT_FUNCTION(scale, sws_scale);
    IMPORT_FUNCTION(scale, sws_freeContext);

    MediaApi()
    {
        ready = ready && avutil_version() == LIBAVUTIL_VERSION_INT && swresample_version() == LIBSWRESAMPLE_VERSION_INT
            && avcodec_version() == LIBAVCODEC_VERSION_INT && avformat_version() == LIBAVFORMAT_VERSION_INT
            && swscale_version() == LIBSWSCALE_VERSION_INT;
    }
};

const MediaApi& mediaApi()
{
    // Process lifetime, shared by import thumbnails and the timeline. Nothing
    // is loaded at startup. Each decoder owns its own stream and frame state.
    static const MediaApi api;
    return api;
}

// Optional and independent of decoding. The installer already supplies
// this build beside the reader. A missing or different build falls back
// to the normal separate FFmpeg renderer, without changing loader paths.
struct FilterApi : Symbols {
    HMODULE filter = MediaApi::load("avfilter-11");
    IMPORT_FUNCTION(filter, avfilter_version);
    IMPORT_FUNCTION(filter, avfilter_graph_alloc);
    IMPORT_FUNCTION(filter, avfilter_graph_free);
    IMPORT_FUNCTION(filter, avfilter_graph_parse_ptr);
    IMPORT_FUNCTION(filter, avfilter_graph_get_filter);
    IMPORT_FUNCTION(filter, avfilter_graph_config);
    IMPORT_FUNCTION(filter, av_buffersrc_add_frame_flags);
    IMPORT_FUNCTION(filter, av_buffersink_get_frame);
    IMPORT_FUNCTION(mediaApi().util, av_frame_get_buffer);

    FilterApi() { ready = ready && avfilter_version() == LIBAVFILTER_VERSION_INT; }
};
#undef IMPORT_FUNCTION

constexpr AVRational micros{1, 1000000};
}

struct FrameReader::Decoder {
    const MediaApi& api = mediaApi();
    PreviewFileStamp stamp;
    AVFormatContext* format = nullptr;
    AVCodecContext* context = nullptr;
    AVStream* video = nullptr;
    AVPacket* packet = nullptr;
    AVFrame* pending = nullptr;
    AVFrame* current = nullptr;
    SwsContext* converter = nullptr;
    qint64 origin = 0, duration = 0;
    qint64 pts = -1, nextPts = -1, sampledEdge = -1;
    qint64 discardedThrough = -1;
    bool canDiscard = false;
    int rotation = 0;
    bool drained = false;
    bool interrupted = false;
    QDeadlineTimer deadline;
    Abort stop;

    ~Decoder()
    {
        if (converter) api.sws_freeContext(converter);
        if (pending) api.av_frame_free(&pending);
        if (current) api.av_frame_free(&current);
        if (packet) api.av_packet_free(&packet);
        if (context) api.avcodec_free_context(&context);
        if (format) api.avformat_close_input(&format);
    }

    bool cancelled()
    {
        if (deadline.hasExpired() || (stop && stop())) interrupted = true;
        return interrupted;
    }
    static int interrupt(void* data)
    {
        return static_cast<Decoder*>(data)->cancelled() ? 1 : 0;
    }

    bool open(const PreviewFileStamp& file, bool poster, bool background = false)
    {
        stamp = file;
        if (!api.ready || file.bytes <= 0 || cancelled()) return false;
        format = api.avformat_alloc_context();
        if (!format) return false;
        format->interrupt_callback = {interrupt, this};
        format->max_streams = 128;
        format->probesize = 5 * 1024 * 1024;
        format->max_analyze_duration = 2 * AV_TIME_BASE;
        AVDictionary* options = nullptr;
        api.av_dict_set(&options, "protocol_whitelist", "file", 0);
        // Do not open nested playlists, concat scripts or input devices
        // while merely browsing a folder.
        api.av_dict_set(&options, "format_whitelist",
            "mov,mp4,m4a,3gp,3g2,mj2,matroska,webm,avi,asf,mpeg,mpegts,flv,ogg,hevc,h264", 0);
        const auto opened = api.avformat_open_input(&format, file.path.toUtf8().constData(), nullptr, &options);
        api.av_dict_free(&options);
        if (opened < 0 || cancelled() || api.avformat_find_stream_info(format, nullptr) < 0) return false;
        for (unsigned i = 0; i < format->nb_streams; ++i) {
            auto* stream = format->streams[i];
            if (stream->codecpar->codec_type == AVMEDIA_TYPE_VIDEO
                && !(stream->disposition & (AV_DISPOSITION_ATTACHED_PIC | AV_DISPOSITION_TIMED_THUMBNAILS))) {
                video = stream;
                break;
            }
        }
        if (!video || video->time_base.num <= 0 || video->time_base.den <= 0) return false;
        const auto* info = video->codecpar;
        if (info->width <= 0 || info->height <= 0 || qint64(info->width) * info->height > 8192LL * 8192) return false;
        const auto* transform = api.av_packet_side_data_get(info->coded_side_data,
            info->nb_coded_side_data, AV_PKT_DATA_DISPLAYMATRIX);
        if (transform) {
            // A phone can record a mirrored display matrix. The scalar
            // rotation angle cannot represent a reflection or a shear.
            // Defer these to FFmpeg's native autorotation in the compositor.
            int32_t matrix[9];
            if (!transform->data || transform->size < sizeof(matrix)) return false;
            std::memcpy(matrix, transform->data, sizeof(matrix));
            const double angle = -api.av_display_rotation_get(matrix);
            const double determinant = double(matrix[0]) * matrix[4] - double(matrix[1]) * matrix[3];
            if (!std::isfinite(angle) || determinant <= 0. || matrix[2] || matrix[5]
                || std::abs(angle - std::round(angle / 90.) * 90.) > .01
                || std::abs(double(matrix[0]) * matrix[3] + double(matrix[1]) * matrix[4]) > determinant * .001)
                return false;
            rotation = (qRound(angle / 90.) * 90 + 360) % 360;
        }
        const auto* implementation = api.avcodec_find_decoder(info->codec_id);
        if (!implementation) return false;
        context = api.avcodec_alloc_context3(implementation);
        if (!context || api.avcodec_parameters_to_context(context, info) < 0) return false;
        context->pkt_timebase = video->time_base;
        context->max_pixels = 8192LL * 8192;
        context->thread_count = (poster || background) ? 2 : 8;
        // ISO media stores one coded picture per sample. Only these known
        // progressive AVC tracks are eligible for a shorter seek preroll.
        canDiscard = !poster && info->codec_id == AV_CODEC_ID_H264
            && info->field_order == AV_FIELD_PROGRESSIVE && info->video_delay > 0
            && format->iformat && QByteArrayView(format->iformat->name).startsWith("mov,");
        if (api.avcodec_open2(context, implementation, nullptr) < 0) return false;
        origin = format->start_time != AV_NOPTS_VALUE ? format->start_time :
            video->start_time == AV_NOPTS_VALUE ? 0 : api.av_rescale_q(video->start_time, video->time_base, micros);
        duration = video->duration > 0 ? api.av_rescale_q(video->duration, video->time_base, micros)
                                      : qMax<qint64>(0, format->duration);
        packet = api.av_packet_alloc();
        current = api.av_frame_alloc();
        pending = api.av_frame_alloc();
        return packet && current && pending && !cancelled();
    }

    bool seek(qint64 target)
    {
        const auto where = api.av_rescale_q(origin + target, micros, video->time_base);
        if (api.av_seek_frame(format, video->index, where, AVSEEK_FLAG_BACKWARD) < 0) return false;
        api.avcodec_flush_buffers(context);
        api.av_frame_unref(pending);
        api.av_frame_unref(current);
        nextPts = pts = discardedThrough = -1;
        drained = false;
        return true;
    }

    bool receive(qint64 edge)
    {
        while (!cancelled()) {
            const auto result = api.avcodec_receive_frame(context, pending);
            if (result == 0) {
                const auto timestamp = pending->best_effort_timestamp;
                if (timestamp == AV_NOPTS_VALUE) return false;
                nextPts = api.av_rescale_q(timestamp, video->time_base, micros) - origin;
                return true;
            }
            if (result != AVERROR(EAGAIN) || drained) return false;
            for (;;) {
                if (cancelled()) return false;
                const auto status = api.av_read_frame(format, packet);
                if (status == AVERROR_EOF) {
                    drained = true;
                    if (api.avcodec_send_packet(context, nullptr) < 0) return false;
                    break;
                }
                if (status < 0) return false;
                const bool wanted = packet->stream_index == video->index;
                if (wanted && canDiscard && packet->pts != AV_NOPTS_VALUE && packet->duration > 0) {
                    const auto time = api.av_rescale_q(packet->pts, video->time_base, micros) - origin;
                    // Never drop references. The decoder takes a per-packet
                    // copy of skip_frame. Use PTS, not B-frame decode order.
                    if (time >= 0 && edge - time > 65000) {
                        context->skip_frame = AVDISCARD_NONREF;
                        discardedThrough = qMax(discardedThrough, time);
                    }
                }
                const int sent = wanted ? api.avcodec_send_packet(context, packet) : 0;
                context->skip_frame = AVDISCARD_DEFAULT;
                api.av_packet_unref(packet);
                if (sent < 0) return false;
                if (wanted) break;
            }
        }
        return false;
    }

    Picture convert(const QSize& bounds)
    {
        if (current->width < 1 || current->height < 1 || cancelled()) return {};
        const auto formatId = static_cast<AVPixelFormat>(current->format);
        const auto* desc = api.av_pix_fmt_desc_get(formatId);
        if (!desc || (desc->flags & AV_PIX_FMT_FLAG_HWACCEL)) return {};
        const auto aspect = current->sample_aspect_ratio;
        double ratio = aspect.num > 0 && aspect.den > 0 ? av_q2d(aspect) : 1.;
        if (!std::isfinite(ratio) || ratio < .01 || ratio > 100.) ratio = 1.;
        const QSize natural(qMax(1, qRound(current->width * ratio)), current->height);
        const auto fit = rotation % 180 ? bounds.transposed() : bounds;
        const auto size = natural.scaled(fit.boundedTo(natural), Qt::KeepAspectRatio);
        if (size.isEmpty()) return {};
        converter = api.sws_getCachedContext(converter, current->width, current->height, formatId,
            size.width(), size.height(), AV_PIX_FMT_BGRA, SWS_BILINEAR, nullptr, nullptr, nullptr);
        if (!converter) return {};
        const bool full = current->color_range == AVCOL_RANGE_JPEG || (desc->flags & AV_PIX_FMT_FLAG_RGB);
        const auto* matrix = api.sws_getCoefficients(current->colorspace == AVCOL_SPC_BT709 ? SWS_CS_ITU709 : SWS_CS_DEFAULT);
        api.sws_setColorspaceDetails(converter, matrix, full, matrix, 1, 0, 65536, 65536);
        // Leave SIMD row and end padding for swscale, then detach the visible area.
        QImage buffer((size.width() + 15) & ~15, size.height()+1, QImage::Format_ARGB32);
        if (buffer.isNull()) return {};
        uint8_t* planes[4]{buffer.bits()};
        int strides[4]{int(buffer.bytesPerLine())};
        if (api.sws_scale(converter, current->data, current->linesize, 0, current->height, planes, strides) != size.height())
            return {};
        QImage image = buffer.copy(QRect({}, size));
        if (rotation) image = image.transformed(QTransform().rotate(rotation));
        // Keep the approximate path a draft for signals which require
        // conversion or a metadata warning in VideoExport::sourceDisplayFilter.
        const auto trc = current->color_trc;
        const auto primaries = current->color_primaries;
        const auto space = current->colorspace;
        const bool sdr = desc->comp[0].depth <= 8 && trc != AVCOL_TRC_SMPTE2084
            && trc != AVCOL_TRC_ARIB_STD_B67 && trc != AVCOL_TRC_BT2020_10
            && trc != AVCOL_TRC_BT2020_12 && trc != AVCOL_TRC_SMPTE428
            && primaries != AVCOL_PRI_BT2020 && primaries != AVCOL_PRI_SMPTE431 && primaries != AVCOL_PRI_SMPTE432
            && space != AVCOL_SPC_BT2020_NCL && space != AVCOL_SPC_BT2020_CL && space != AVCOL_SPC_ICTCP;
        return {image, pts, sdr};
    }

    qint64 seekTarget(qint64 edge) const
    {
        const auto tick = qMax<qint64>(1, api.av_rescale_q(1, video->time_base, micros));
        return qMax<qint64>(0, edge - tick);
    }

    // A playhead on the first frame of a GOP can be cheap even when its
    // shutter needs the entire preceding GOP. Display that frame first.
    bool crossesKeyframe(qint64 first, qint64 priority) const
    {
        if (!priority || (pts >= 0 && pts < first && priority - pts <= 500000)) return false;
        const auto index = [&](qint64 edge) {
            const auto where = api.av_rescale_q(origin + seekTarget(edge), micros, video->time_base);
            return api.av_index_search_timestamp(video, where, AVSEEK_FLAG_BACKWARD);
        };
        const int earlier = index(first);
        return earlier >= 0 && index(priority) > earlier;
    }

    bool thumbnail(qint64 edge, qint64 lookback)
    {
        // Avoid decoding seconds of preroll for a tile spanning many
        // seconds. Verify the actual presentation time after reordering.
        if (!seek(seekTarget(edge)) || !receive(edge)) return false;
        if (nextPts < edge && nextPts >= edge - 1 - lookback) {
            api.av_frame_move_ref(current, pending);
            pts = nextPts;
            return true;
        }
        return advance(edge);
    }

    bool advance(qint64 edge)
    {
        edge = qMax<qint64>(1, edge);
        if (current->width && pts < edge && pending->width && nextPts >= edge)
            return true;
        if ((current->width && (pts >= edge || drained || edge - pts > 500000)) ||
            (!current->width && edge > 100000)) {
            // Seek before the upper half-frame boundary even when it lands
            // exactly on a keyframe. The frame at that boundary is excluded.
            if (!seek(seekTarget(edge))) return false;
        }
        // Keep a one-frame lookahead so adjacent frame steps reuse the same
        // decoder and VFR holds are decided by timestamps, not an average FPS.
        bool retried = false;
        while (!cancelled()) {
            if (!pending->width && !receive(edge)) {
                if (!drained) return false;
                break;
            }
            if (nextPts >= edge) {
                if (current->width) break;
                // With reordered frames a demuxer may position by decode
                // time. A keyframe can have DTS < target but PTS > target.
                // Never present that future keyframe as the requested one.
                const auto streamStart = video->start_time == AV_NOPTS_VALUE ? AV_NOPTS_VALUE :
                    api.av_rescale_q(video->start_time, video->time_base, micros) - origin;
                if (nextPts != streamStart) {
                    if (retried || !seek(qMax<qint64>(0, edge - 500000))) return false;
                    retried = true;
                    continue;
                }
                // A genuinely delayed stream extends its first picture
                // backwards, as in the production fps=start_time=0 filter.
            }
            api.av_frame_unref(current);
            api.av_frame_move_ref(current, pending);
            pts = nextPts;
            if (pts >= edge) break;
        }
        if (cancelled() || !current->width) return false;
        if (canDiscard && discardedThrough >= 0 && discardedThrough > pts) {
            // An unevenly spaced source can hold even a non-reference
            // picture across the requested boundary. Retry unabridged and
            // keep full decoding for the remainder of this stream.
            canDiscard = false;
            if (!seek(qMax<qint64>(0, edge - 500000))) return false;
            return advance(edge);
        }
        return true;
    }

    Picture sample(qint64 edge, const QSize& bounds)
    {
        return advance(edge) ? convert(bounds) : Picture{};
    }
};
#else
struct FrameReader::Decoder {};
#endif

FrameReader::FrameReader() = default;
FrameReader::FrameReader(Usage mode) : usage(mode) {}
FrameReader::~FrameReader() = default;

bool FrameReader::canStepTo(const QString& source, qint64 edgeUs) const
{
#ifdef CAZY_NATIVE_FRAME_READER
    return decoder && !decoder->interrupted && decoder->stamp.path == source
        && decoder->current && decoder->current->width > 0 && edgeUs > decoder->pts
        && edgeUs - decoder->pts <= 100000;
#else
    Q_UNUSED(source)
    Q_UNUSED(edgeUs)
    return false;
#endif
}

FrameReader::Picture FrameReader::before(const QString& source, qint64 edgeUs, const QSize& bounds, const Abort& abort)
{
    Picture picture;
    if (!bounds.isEmpty() && read(source, edgeUs, abort, bounds, &picture)) return picture;
    return {};
}

FrameReader::Picture FrameReader::filmstrip(const QString& source, qint64 atUs, qint64 lookbackUs, const Abort& abort)
{
    Picture picture;
    const auto tolerance = qBound(0LL, lookbackUs, 2500000LL);
    if (usage == Usage::Background && atUs >= 0
        && read(source, atUs + 1, abort, {128, 72}, &picture, 0, tolerance)) return picture;
    return {};
}

std::shared_ptr<const PausedSourceFrame> FrameReader::readOriginal(const QString& source, qint64 edgeUs,
                                                                   const Abort& abort, qint64 priorityEdgeUs)
{
    return read(source, edgeUs, abort, {}, nullptr, priorityEdgeUs) ? original(source, edgeUs) : nullptr;
}

bool FrameReader::read(const QString& source, qint64 edgeUs, const Abort& abort, const QSize& bounds,
                       Picture* picture, qint64 priorityEdgeUs, qint64 lookbackUs)
{
#ifdef CAZY_NATIVE_FRAME_READER
    const auto stamp = PreviewFileStamp::read(QFileInfo(source));
    if (stamp.bytes <= 0) return false;
    const bool reopen = !decoder || decoder->stamp != stamp || decoder->interrupted;
    if (reopen) decoder = std::make_unique<Decoder>();
    decoder->stop = abort;
    decoder->deadline = QDeadlineTimer(2800);
    const bool ready = !reopen || decoder->open(stamp, false, usage == Usage::Background);
    if (ready && decoder->crossesKeyframe(edgeUs, priorityEdgeUs)) {
        decoder->stop = {};
        return false;
    }
    const bool ok = ready && (lookbackUs > 0
        ? decoder->thumbnail(edgeUs, lookbackUs) : decoder->advance(edgeUs));
    if (ok && picture) *picture = decoder->convert(bounds);
    decoder->stop = {};
    if (!ok || (picture && picture->image.isNull()) || !stamp.unchanged()) {
        decoder.reset();
        return false;
    }
    decoder->sampledEdge = lookbackUs ? -1 : edgeUs;
    return true;
#else
    Q_UNUSED(source)
    Q_UNUSED(edgeUs)
    Q_UNUSED(bounds)
    Q_UNUSED(abort)
    Q_UNUSED(picture)
    Q_UNUSED(lookbackUs)
    Q_UNUSED(priorityEdgeUs)
    return false;
#endif
}

std::shared_ptr<const PausedSourceFrame> FrameReader::original(const QString& source, qint64 edgeUs) const
{
#ifdef CAZY_NATIVE_FRAME_READER
    if (!decoder || decoder->sampledEdge != edgeUs || decoder->stamp.path != QFileInfo(source).absoluteFilePath()
        || decoder->interrupted || decoder->origin || decoder->rotation
        || !decoder->current || decoder->pts < 0 || decoder->pts >= edgeUs) return {};
    const auto& frame = *decoder->current;
    const auto& info = *decoder->video->codecpar;
    // Leave non-square pixels, display matrices, interlace, offsets, HDR and
    // uncommon layouts to the existing source reader in the final renderer.
    const auto square = [](AVRational ratio) { return ratio.num == 0 || (ratio.num > 0 && ratio.num == ratio.den); };
    if ((info.codec_id != AV_CODEC_ID_H264 && info.codec_id != AV_CODEC_ID_HEVC)
        || frame.format != AV_PIX_FMT_YUV420P || info.format != frame.format
        || frame.width < 2 || frame.height < 2 || frame.width % 2 || frame.height % 2
        || frame.width != info.width || frame.height != info.height
        || qint64(frame.width) * frame.height > 4096LL * 2160
        || frame.flags & (AV_FRAME_FLAG_INTERLACED | AV_FRAME_FLAG_CORRUPT | AV_FRAME_FLAG_DISCARD)
        || frame.decode_error_flags || frame.crop_left || frame.crop_right || frame.crop_top || frame.crop_bottom
        || frame.pts == AV_NOPTS_VALUE || frame.pts != frame.best_effort_timestamp
        || decoder->video->start_time != 0 || !square(frame.sample_aspect_ratio)
        || !square(decoder->video->sample_aspect_ratio) || !square(info.sample_aspect_ratio)
        || decoder->api.av_packet_side_data_get(info.coded_side_data, info.nb_coded_side_data, AV_PKT_DATA_DISPLAYMATRIX)
        || (frame.color_primaries != AVCOL_PRI_UNSPECIFIED && frame.color_primaries != AVCOL_PRI_BT709)
        || (frame.color_trc != AVCOL_TRC_UNSPECIFIED && frame.color_trc != AVCOL_TRC_BT709)
        || (frame.colorspace != AVCOL_SPC_UNSPECIFIED && frame.colorspace != AVCOL_SPC_BT709)
        || (frame.color_range != AVCOL_RANGE_UNSPECIFIED && frame.color_range != AVCOL_RANGE_MPEG)) return {};
    auto result = std::make_shared<PausedSourceFrame>();
    result->source = decoder->stamp;
    result->edgeUs = edgeUs;
    result->stream = decoder->video->index;
    result->size = QSize(frame.width, frame.height);
    result->matrix = frame.colorspace;
    result->primaries = frame.color_primaries;
    result->transfer = frame.color_trc;
    result->range = frame.color_range;
    result->chroma = frame.chroma_location;
    // Some game recorders omit the MP4 sample-aspect box. When the
    // bitstream and decoded picture both declare square pixels this
    // is still a known shape. Conflicting ratios were rejected above.
    const bool declaredSquare = decoder->video->sample_aspect_ratio.num > 0
        || (frame.sample_aspect_ratio.num > 0 && info.sample_aspect_ratio.num > 0);
    result->squareLimited709 = declaredSquare && frame.color_range == AVCOL_RANGE_MPEG
        && frame.colorspace == AVCOL_SPC_BT709 && frame.color_primaries == AVCOL_PRI_BT709
        && frame.color_trc == AVCOL_TRC_BT709;
    // Keep an entirely untagged stream untagged, just as the rawvideo
    // input does. Partial and conflicting declarations still use the CLI.
    result->squareUntagged = declaredSquare && frame.color_range == AVCOL_RANGE_UNSPECIFIED
        && frame.colorspace == AVCOL_SPC_UNSPECIFIED && frame.color_primaries == AVCOL_PRI_UNSPECIFIED
        && frame.color_trc == AVCOL_TRC_UNSPECIFIED && info.color_range == AVCOL_RANGE_UNSPECIFIED
        && info.color_space == AVCOL_SPC_UNSPECIFIED && info.color_primaries == AVCOL_PRI_UNSPECIFIED
        && info.color_trc == AVCOL_TRC_UNSPECIFIED;
    result->planes.resizeForOverwrite(frame.width * frame.height * 3 / 2);
    char* dest = result->planes.data();
    for (int plane = 0; plane < 3; ++plane) {
        const int width = plane == 0 ? frame.width : frame.width / 2;
        const int height = plane == 0 ? frame.height : frame.height / 2;
        if (!frame.data[plane] || frame.linesize[plane] < width) return {};
        for (int row = 0; row < height; ++row) {
            std::memcpy(dest, frame.data[plane] + qsizetype(row) * frame.linesize[plane], width);
            dest += width;
        }
    }
    return result;
#else
    Q_UNUSED(source)
    Q_UNUSED(edgeUs)
    return {};
#endif
}

QImage renderPausedSpatial(const EditClip& clip, const PausedSourceFrame& source, const QSize& canvas,
                           int fps, const FrameReader::Abort& abort, qint64 sourceFrame)
{
#ifdef CAZY_NATIVE_FRAME_READER
    const auto stopped = [&] { return abort && abort(); };
    const auto w = source.size.width(), h = source.size.height();
    const auto limited = source.squareLimited709;
    if (stopped() || !source.spatialColor() || w < 2 || h < 2 || w > 8192 || h > 8192 || w % 2 || h % 2
        || qint64(w) * h > 4096LL * 2160 || source.planes.size() != qint64(w) * h * 3 / 2
        || source.stream < 0 || source.edgeUs <= 0
        || source.matrix != (limited ? AVCOL_SPC_BT709 : AVCOL_SPC_UNSPECIFIED)
        || source.primaries != (limited ? AVCOL_PRI_BT709 : AVCOL_PRI_UNSPECIFIED)
        || source.transfer != (limited ? AVCOL_TRC_BT709 : AVCOL_TRC_UNSPECIFIED)
        || source.range != (limited ? AVCOL_RANGE_MPEG : AVCOL_RANGE_UNSPECIFIED)
        || source.chroma < 0 || source.chroma >= AVCHROMA_LOC_NB
        || !source.source.intact()) return {};
    const auto filters = pausedSpatialGraph(clip, source.size, canvas, fps, sourceFrame, limited).toUtf8();
    if (filters.isEmpty() || stopped()) return {};
    const auto& api = mediaApi();
    if (!api.ready) return {};
    static const FilterApi local;
    if (!local.ready || stopped()) return {};

    // This graph owns only one source frame and one output. Never share
    // filter state across seeks. Keep the worker's existing cancellation
    // boundary between each phase and limit graph parallelism explicitly.
    auto* graph = local.avfilter_graph_alloc();
    if (!graph) return {};
    const auto cleanup = qScopeGuard([&] { local.avfilter_graph_free(&graph); });
    graph->nb_threads = 2;
    if (local.avfilter_graph_parse_ptr(graph, filters.constData(), nullptr, nullptr, nullptr) < 0) return {};
    auto* input = local.avfilter_graph_get_filter(graph, "buffer@picture");
    auto* output = local.avfilter_graph_get_filter(graph, "buffersink@display");
    if (!input || !output || stopped() || local.avfilter_graph_config(graph, nullptr) < 0 || stopped()) return {};

    auto* frame = api.av_frame_alloc();
    if (!frame) return {};
    const auto release = qScopeGuard([&] { api.av_frame_free(&frame); });
    frame->width = w;
    frame->height = h;
    frame->format = AV_PIX_FMT_YUV420P;
    frame->sample_aspect_ratio = {1, 1};
    frame->colorspace = static_cast<AVColorSpace>(source.matrix);
    frame->color_range = static_cast<AVColorRange>(source.range);
    frame->color_primaries = static_cast<AVColorPrimaries>(source.primaries);
    frame->color_trc = static_cast<AVColorTransferCharacteristic>(source.transfer);
    frame->chroma_location = static_cast<AVChromaLocation>(source.chroma);
    frame->pts = 0;
    frame->duration = 1;
    if (local.av_frame_get_buffer(frame, 32) < 0) return {};
    const char* bytes = source.planes.constData();
    for (int plane = 0; plane < 3; ++plane) {
        const auto width = plane ? w / 2 : w;
        const auto height = plane ? h / 2 : h;
        for (int row = 0; row < height; ++row) {
            if (!(row % 64) && stopped()) return {};
            std::memcpy(frame->data[plane] + qsizetype(row) * frame->linesize[plane], bytes, width);
            bytes += width;
        }
    }
    // add_frame takes the references and resets the frame on success, so
    // the same empty shell can receive the output without extra buffers.
    if (stopped() || local.av_buffersrc_add_frame_flags(input, frame, 0) < 0
        || local.av_buffersrc_add_frame_flags(input, nullptr, 0) < 0 || stopped()
        || local.av_buffersink_get_frame(output, frame) < 0 || stopped()
        || frame->format != AV_PIX_FMT_RGBA || frame->width != canvas.width() || frame->height != canvas.height()
        || !frame->data[0] || frame->linesize[0] < frame->width * 4 || !source.source.unchanged()) return {};
    return QImage(frame->data[0], frame->width, frame->height, frame->linesize[0], QImage::Format_RGBA8888).copy();
#else
    Q_UNUSED(clip)
    Q_UNUSED(sourceFrame)
    Q_UNUSED(source)
    Q_UNUSED(canvas)
    Q_UNUSED(fps)
    Q_UNUSED(abort)
    return {};
#endif
}

QImage FrameReader::poster(const QString& source, const QSize& bounds)
{
#ifdef CAZY_NATIVE_FRAME_READER
    const auto file = PreviewFileStamp::read(QFileInfo(source));
    Decoder worker;
    worker.deadline = QDeadlineTimer(1800);
    if (!worker.open(file, true)) return {};
    const auto time = qBound(1LL, worker.duration / 5, 2500000LL);
    QImage image = worker.sample(time, bounds).image;
    if (image.isNull()) return {};
    // Retry a black lead-in once. Avoid scanning an entire folder's footage.
    const auto sample = image.scaled(12, 8).convertToFormat(QImage::Format_Grayscale8);
    int peak = 0;
    for (int y = 0; y < sample.height(); ++y)
        for (int x = 0; x < sample.width(); ++x)
            peak = qMax(peak, int(sample.constScanLine(y)[x]));
    if (peak < 22 && worker.duration > 0) {
        const auto alternative = worker.sample(worker.duration / 2, bounds).image;
        if (!alternative.isNull()) image = alternative;
    }
    return image;
#else
    Q_UNUSED(source)
    Q_UNUSED(bounds)
    return {};
#endif
}
