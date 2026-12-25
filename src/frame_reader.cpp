#include "frame_reader.h"
#include "preview_stamp.h"

#include <QCoreApplication>
#include <QDeadlineTimer>
#include <QDir>
#include <QFileInfo>
#include <QTransform>
#include <algorithm>
#include <cmath>
#include <cstring>

#ifdef CAZY_NATIVE_FRAME_READER
#include <qt_windows.h>
extern "C" {
#include <libavcodec/avcodec.h>
#include <libavformat/avformat.h>
#include <libavutil/display.h>
#include <libavutil/pixdesc.h>
#include <libswscale/swscale.h>
}

namespace {
// Do not search the working directory or change PATH. Installed tools use
// FFmpeg 8 whereas Qt's own multimedia backend uses FFmpeg 7. If the optional
// libraries aren't present the editor's ordinary preview path stays usable.
struct MediaApi {
    static HMODULE load(const QString& name)
    {
        const auto path = QDir::toNativeSeparators(
            QCoreApplication::applicationDirPath() + "/tools/ffmpeg/" + name + ".dll");
        return LoadLibraryExW(reinterpret_cast<LPCWSTR>(path.utf16()), nullptr,
                             LOAD_LIBRARY_SEARCH_DLL_LOAD_DIR | LOAD_LIBRARY_SEARCH_SYSTEM32);
    }
    HMODULE util = load("avutil-60");
    HMODULE codec = load("avcodec-62");
    HMODULE format = load("avformat-62");
    HMODULE scale = load("swscale-9");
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
#define IMPORT_FUNCTION(library, name) decltype(&::name) name = symbol<decltype(&::name)>(library, #name)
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
    IMPORT_FUNCTION(format, av_read_frame);
    IMPORT_FUNCTION(scale, sws_getCachedContext);
    IMPORT_FUNCTION(scale, sws_setColorspaceDetails);
    IMPORT_FUNCTION(scale, sws_getCoefficients);
    IMPORT_FUNCTION(scale, sws_scale);
    IMPORT_FUNCTION(scale, sws_freeContext);
#undef IMPORT_FUNCTION
};

const MediaApi& mediaApi()
{
    // Process lifetime, shared by import thumbnails and the timeline. Nothing
    // is loaded at startup. Each decoder owns its own stream and frame state.
    static const MediaApi api;
    return api;
}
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
    qint64 pts = -1, nextPts = -1;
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

    bool open(const PreviewFileStamp& file, bool poster)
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
        context->thread_count = poster ? 2 : 8;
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
        nextPts = pts = -1;
        drained = false;
        return true;
    }

    bool receive()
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
                const int sent = wanted ? api.avcodec_send_packet(context, packet) : 0;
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

    Picture sample(qint64 edge, const QSize& bounds)
    {
        edge = qMax<qint64>(1, edge);
        if (current->width && pts < edge && pending->width && nextPts >= edge)
            return convert(bounds);
        if ((current->width && (pts >= edge || drained || edge - pts > 500000)) ||
            (!current->width && edge > 100000)) {
            // Seek before the upper half-frame boundary even when it lands
            // exactly on a keyframe. The frame at that boundary is excluded.
            if (!seek(qMax<qint64>(0, edge - qMax<qint64>(1, api.av_rescale_q(1, video->time_base, micros)))))
                return {};
        }
        // Keep a one-frame lookahead so adjacent frame steps reuse the same
        // decoder and VFR holds are decided by timestamps, not an average FPS.
        bool retried = false;
        while (!cancelled()) {
            if (!pending->width && !receive()) {
                if (!drained) return {};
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
                    if (retried || !seek(qMax<qint64>(0, edge - 500000))) return {};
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
        if (cancelled() || !current->width) return {};
        return convert(bounds);
    }
};
#else
struct FrameReader::Decoder {};
#endif

FrameReader::FrameReader() = default;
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
#ifdef CAZY_NATIVE_FRAME_READER
    const auto stamp = PreviewFileStamp::read(QFileInfo(source));
    if (stamp.bytes <= 0 || bounds.isEmpty()) return {};
    const bool reopen = !decoder || decoder->stamp != stamp || decoder->interrupted;
    if (reopen) decoder = std::make_unique<Decoder>();
    decoder->stop = abort;
    decoder->deadline = QDeadlineTimer(2800);
    if (reopen && !decoder->open(stamp, false)) {
        decoder.reset();
        return {};
    }
    auto picture = decoder->sample(edgeUs, bounds);
    decoder->stop = {};
    if (picture.image.isNull() || !stamp.unchanged()) {
        decoder.reset();
        return {};
    }
    return picture;
#else
    Q_UNUSED(source)
    Q_UNUSED(edgeUs)
    Q_UNUSED(bounds)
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
