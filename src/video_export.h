#pragma once

#include "edit_clip.h"
#include "preview_stamp.h"

#include <QCache>
#include <QHash>
#include <QImage>
#include <QJsonArray>
#include <QJsonObject>
#include <QList>
#include <QProcess>
#include <QTimer>
#include <QElapsedTimer>
#include "render_ram_guard.h"
#include <QTemporaryDir>
#include <memory>

struct PausedSourceFrame;
using PausedFrames = QList<std::shared_ptr<const PausedSourceFrame>>;

struct ExportSettings {
    int width = 1920;
    int height = 1080;
    int fps = 30;
    int quality = 20;
    bool preferHardware = true;
    qint64 rangeStartMs = 0;
    qint64 rangeDurationMs = 0;
    double masterVolume = 1.0;
    QHash<int, double> trackVolumes;
    ProjectCanvas canvas;
    QHash<int, TrackAudioEffect> trackAudioEffects;
    QJsonArray studioFx;
    QJsonObject studioMotion;
    bool preview = false;
    QString studioEncodeProfile; // Explicit Studio HQ output profile; empty retains native defaults.

    // A marked interval needs both endpoints rounded on the timeline grid.
    // Request-sized preview chunks and one-frame probes instead ask for a
    // duration, which is rounded independently from the start.
    bool absoluteRange = false;
    bool timelinePlayback = false;    // Includes full-quality automatic playback caches.
    bool blendPreviewMotion = false; // Only for opt-in smooth timeline movies.
    bool reviewUsesSound(const EditClip& clip) const
    {
        return !clip.isTitle() && clip.builtInAudioEnabled() && masterVolume > 0
            && clip.volume > 0 && trackVolumes.value(clip.track, 1.) > 0;
    }
    void setTimelineRange(qint64 first, qint64 endExclusive)
    {
        rangeStartMs = first;
        rangeDurationMs = first >= 0 && endExclusive > first ? endExclusive - first : -1;
        absoluteRange = true;
    }
};

// Same title rasterizer used by the shared preview/export pipeline.
QImage titleRasterPreview(const EditClip& clip, int width, int height, double localMs = 1200, int fps = 0);

class VideoExport final : public QObject {
    Q_OBJECT

public:
    explicit VideoExport(QObject* parent = nullptr);
    ~VideoExport() override;
    // The editor can play a bounded raw draft as soon as enough samples
    // have arrived. The two queues run independently so a mix edit does
    // not restart image processing and a grade does not re-stretch sound.
    enum class ReviewTrack { Picture, Sound };
    // Pictures are planar 4:2:0, limited BT.601 throughout the block.
    struct ReviewBuffer {
        QByteArray data; // owned and read on the rendering event loop
    };
    void startReview(const QList<EditClip>& clips, ExportSettings options, ReviewTrack track,
                     const std::shared_ptr<ReviewBuffer>& buffer);
    void clearReviewCache();
    qsizetype reviewCacheBytes() const { return memoBytes; }
    quint64 stretchHits() const { return reusedAudio; }
    static bool samePreviewSound(const QList<EditClip>& a, const QList<EditClip>& b);
    static bool isAvailable();
    static QString ffmpegExecutable();
    static QString ffprobeExecutable();
    // An empty filter with no error means the input is already display-ready.
    static QString sourceDisplayFilter(const QJsonObject& stream, QString& error);
    bool isRunning() const;
    void start(const QList<EditClip>& clips, const QString& destination, bool preferHardware = true);
    void start(const QList<EditClip>& clips, const QString& destination, const ExportSettings& settings);
    // Account for adjacency-sensitive split reconstruction before identifying
    // a mix-only change. The caller also matches the canvas, FX and range.
    static bool samePreviewPictures(const QList<EditClip>& a, const QList<EditClip>& b, bool smooth = false);
    // Preview cache only. The caller must verify picture identity and exact timeline span.
    // A false result leaves the cached preview alone. Retry with start() for a full render.
    void startPreviewRemix(const QList<EditClip>& input, const QString& destination,
                           const ExportSettings& options, const QString& cachedVideo);
    // Render one final, silent timeline picture at rangeStartMs. The image is
    // available after finished(true, ...), without opening a movie decoder.
    void startPausedFrame(const QList<EditClip>& input, const ExportSettings& options,
                          PausedFrames originals = {});
    bool usedPausedOriginal() const { return originalSent; }
    QImage pausedFrame() const { return isRunning() ? QImage{} : pausedImage; }
    // Private preview pipeline for radial origin placement. A single still
    // is returned in memory via effectInput() after a successful finished().
    void startEffectInput(const EditClip& clip, int beforeLayer, qint64 localMs, const ProjectCanvas& canvas);
    QImage effectInput() const { return inputImage; }
    void cancel();

signals:
    void progressChanged(int percent);
    void stageChanged(const QString& stage);
    void finished(bool success, const QString& detail);

private:
    enum class Step { Idle, DrawTitles, Review, ProbeRemix, Remix, PrepareStudioFx, Probe, CheckRubberBand, NormalizeStereo, VelocityDecode, VelocityStretch, PrepareStudioMotion,
        GpuCapture, GpuRender, StudioFxIntermediate, Render, Assemble, Transfer, EffectInput, PausedFrame };
    enum class Output { Movie, EffectInput, PausedFrame, ReviewSound, ReviewPicture };
    enum class StretchTool { Unchecked, Missing, Unsupported, Portable, Version400 };
    enum class DeliverySignal { Automatic, Limited709, Full709 };
    struct Streams {
        int video = -1;
        int audio = -1;
        bool still = false;
        int width = 0;
        int height = 0;
        int audioChannels = 0;
        bool coarseAudio = false;
        bool alpha = false;
        QString displayFilter;
        QString displayError;
        int videoSeekGridMs = 1;
        double constantFps = 0.;
        bool reorderedVideo = false;
        bool squareUnrotated = false;
        bool limited709 = false;
        bool full709 = false;
    };
    struct Probe {
        PreviewFileStamp source;
        Streams streams;
    };
    struct Layer {
        EditClip clip;
        qint64 firstFrame = 0;
        qint64 frames = 0;
        qint64 sourceFrame = 0;
        qint64 prerollFrames = 0;
        QString motionPath;
        qint64 motionStartFrame = 0;
        QString velocityAudio;
        QString stereoAudio;
        qint64 stereoSourceStartMs = 0;
        qint64 audioHandleMs = 0;
    };
    struct RenderWindow { qint64 firstFrame; qint64 frames; };

    void begin(const QList<EditClip>& input, const QString& target, const ExportSettings& options, Output mode,
               PausedFrames originals = {}, const QString& cachedVideo = {});
    bool remixing() const { return !remixSource.path.isEmpty(); }
    bool audioOnly() const { return remixing() || outputMode == Output::ReviewSound; }
    bool pictureOnly() const { return outputMode == Output::PausedFrame || outputMode == Output::ReviewPicture; }
    void streamReview(QStringList args);
    qint64 frameAt(qint64 milliseconds) const;
    qint64 transitionLength(const EditClip& clip) const;
    void planRenderWindows();
    void boundGpuWindows();
    void probeNext();
    bool convertsHdr() const;
    void prepareVelocityAudio();
    void prepareStudioMotion();
    void render(qsizetype firstVideoLayer = 0);
    qsizetype originalOffset(const Layer& layer) const;
    QHash<qsizetype, QString> prepareOriginals(const QList<Layer>& renderLayers, QStringList& args,
                                              QStringList& graph) const;
    QStringList gpuResultInputs() const;
    QStringList colorRefreshOptions(RenderWindow window) const;
    DeliverySignal deliverySignal() const;
    QStringList deliveryEncoderSettings() const;
    void encodeWindow(QStringList arguments, bool useOriginals = false);
    void assemble();
    void publishOutput();
    void launch(Step nextStep, const QString& program, const QStringList& arguments);
    void processFinished(int code, QProcess::ExitStatus status);
    void readOutput();
    void readErrors();
    void finish(bool success, const QString& detail);

    QProcess process;
    CazyRam::WorkerJob ramJob;
    QTimer ramWatch;
    QString ramFailure;
    QElapsedTimer motionActivity;
    int motionProgress = -1;
    bool motionPrepared = false;
    Step step = Step::Idle;
    QList<Layer> layers;
    QList<RenderWindow> windows;
    QHash<QString, Streams> streamCache;
    QCache<QString, Probe> pausedProbes{128};
    QHash<QString, PreviewFileStamp> pausedSources;
    PausedFrames pausedOriginals;
    bool originalSent = false;
    ExportSettings settings;
    Output outputMode = Output::Movie;
    PreviewFileStamp remixSource;
    struct StretchKey {
        PreviewFileStamp source, decoder, stretcher;
        qint64 start = 0, first = 0, last = 0;
        int stream = -1;
        double speed = 1.;
        QList<VelocityKey> keys;
        bool operator==(const StretchKey&) const = default;
    };
    struct Stretched {
        StretchKey key;
        QByteArray wave;
    };
    StretchKey stretchKey(const Layer& layer) const;
    bool restoreStretch(Layer& layer);
    void rememberStretch(const Layer& layer);
    QList<Stretched> stretched;
    qsizetype memoBytes = 0;
    quint64 reusedAudio = 0;
    std::shared_ptr<ReviewBuffer> review;
    qint64 expectedBytes = 0;
    QImage inputImage;
    QImage pausedImage;
    qsizetype pausedBytes = 0;
    QString ffmpeg;
    QString ffprobe;
    QString destination;
    QByteArray standardOutput;
    QByteArray standardError;
    qsizetype probeIndex = 0;
    qsizetype velocityIndex = 0;
    QString rubberBand;
    StretchTool stretchTool = StretchTool::Unchecked;
    qsizetype renderIndex = 0;
    qint64 totalFrames = 0;
    qsizetype encoderIndex = 0;
    bool gpuEnabled = false;
    bool gpuComposite = false;
    bool cancelled = false;
    QString glShader;
    QString studioFxGraph;
    QString studioFxFFmpeg;
    qint64 glStart = 0;
    qint64 glLength = 0;
    qsizetype glNextLayer = 0;
    struct Scratch;
    std::shared_ptr<Scratch> temporary;
    std::unique_ptr<QTemporaryDir> delivery;
};
