#pragma once

#include <QCache>
#include <QFutureWatcher>
#include <QImage>
#include <QList>
#include <QSet>
#include <QTimer>
#include <atomic>
#include <functional>
#include <memory>

// The timeline's poster and portable decoder share a single small, hidden
// FFmpeg process implementation. Neither touches the playback transport.
QImage timelinePoster(const QString& path, qint64 inMs, bool still,
                      const std::function<bool()>& cancelled = {});

// Called on the GUI thread. Each paint supplies only the visible requests.
// A worker owns one local decoder and never retains a pointer to the view.
class TimelineFilmstrip final : public QObject {
public:
    TimelineFilmstrip(QObject* parent, std::function<void()> redraw);
    ~TimelineFilmstrip() override;

    void begin();
    QImage picture(const QString& source, qint64 sourceUs, qint64 lookbackUs);
    void end();
    void cancel(bool clearCache);
    void forget(const QString& path);

    static constexpr int visibleLimit = 240;
    static constexpr int cacheLimit = 384;
    static constexpr int batchLimit = 6;

private:
    struct Key {
        QString path;
        qint64 at;
        qint64 lookback;
        bool operator==(const Key&) const = default;
        friend size_t qHash(const Key& key, size_t seed = 0) noexcept
        {
            return qHashMulti(seed, key.path, key.at, key.lookback);
        }
    };
    using Batch = QList<QPair<Key, QImage>>;
    void start();
    void finished();

    QCache<Key, QImage> cache{cacheLimit};
    QSet<Key> visible;
    QList<Key> requests, pending, active;
    std::function<void()> refresh;
    QTimer delay;
    QFutureWatcher<Batch> watcher;
    std::shared_ptr<std::atomic_bool> stop;
    bool continuing = false;
    bool cold = true;
};
