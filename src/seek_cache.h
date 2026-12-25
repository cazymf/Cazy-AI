#pragma once

#include "preview_stamp.h"

#include <QFutureWatcher>
#include <QHash>
#include <QTemporaryDir>
#include <QTimer>
#include <atomic>
#include <memory>

// Optional session-only seek accelerator. The original media remains the
// authority for every settled frame, playback, edits, and exports.
class SeekCache final : public QObject {
public:
    struct Entry {
        std::shared_ptr<QTemporaryDir> folder;
        PreviewFileStamp source;
        PreviewFileStamp preview;
    };
    using Ready = QHash<QString, Entry>;

    explicit SeekCache(QObject* parent = nullptr);
    ~SeekCache() override;
    void setEnabled(bool enabled);
    bool isEnabled() const { return allowed; }
    void clear();
    void consider(const PreviewFileStamp& file);
    Ready snapshot() const { return ready; }
    QString summary() const;

private:
    void launch();
    bool allowed = false;
    QTimer idle;
    QFutureWatcher<Entry> worker;
    QHash<QString, PreviewFileStamp> checked;
    QList<PreviewFileStamp> queue;
    Ready ready;
    std::shared_ptr<std::atomic_bool> stop;
};
