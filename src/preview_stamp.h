#pragma once

#include <QDateTime>
#include <QFileInfo>

// Reusing a path does not mean the source, proxy or rendered output
// still belongs to the same generation. No media bytes are read on hits.
struct PreviewFileStamp {
    QString path;
    qint64 bytes = -1;
    QDateTime modified;
    QDateTime created;
    // Native change time catches local in-place saves which restore mtime
    // and length. Zero where the filesystem does not supply this stamp.
    qint64 changed = 0;
    static PreviewFileStamp read(const QFileInfo& file);
    bool unchanged() const;
    bool intact() const { return bytes > 0 && unchanged(); }
    bool operator==(const PreviewFileStamp&) const = default;
};
