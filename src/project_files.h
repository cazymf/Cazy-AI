#pragma once

#include <QFile>
#include <QFileInfo>
#include <QSaveFile>
#include <utility>

// A document's on-disk identity is UI state, never part of an EditProject
// or its undo snapshots. Keep one shared, bounded byte buffer per open
// file in RAM. A null buffer means the destination must be new. No extra
// project files, filenames or metadata are persisted in settings.
struct ProjectFileGuard {
    static constexpr qint64 limit = 16 * 1024 * 1024;
    QByteArray contents;
    bool conflict = false;

    static bool read(const QString& path, QByteArray& bytes, QString& error)
    {
        QFile file(path);
        if (!file.open(QIODevice::ReadOnly)) {
            error = file.errorString();
            return false;
        }
        const auto size = file.size();
        if (size < 0) {
            error = "Could not determine this file's size. Check that it is still available.";
            return false;
        }
        if (size > limit) {
            error = "This project exceeds the 16 MB limit. Open a smaller version or a recovery copy.";
            return false;
        }
        bytes = file.read(size + 1);
        if (file.error() != QFileDevice::NoError || bytes.size() != size || !file.atEnd()) {
            error = "Could not read a complete project. Check the file and try again.";
            return false;
        }
        if (!size) bytes = QByteArray(""); // An existing empty file still requires approval.
        return true;
    }

    bool observe(const QString& path, QString& error)
    {
        QByteArray bytes;
        if (!read(path, bytes, error)) return false;
        contents = std::move(bytes);
        return true;
    }

    bool matches(const QString& path) const
    {
        const QFileInfo info(path);
        if (contents.isNull()) return !info.exists() && !info.isSymLink();
        if (!info.isFile() || info.size() != contents.size()) return false;
        ProjectFileGuard current;
        QString error;
        return current.observe(path, error) && contents == current.contents;
    }

    static bool publish(const QString& path, const QByteArray& bytes, QString& error, ProjectFileGuard* guard)
    {
        QSaveFile file(path);
        if (!file.open(QIODevice::WriteOnly) || file.write(bytes) != bytes.size() || !file.flush()) {
            error = file.errorString();
            return false;
        }
        // Recheck the actual target directly before the atomic replacement,
        // after any user dialogs and after staging the new bytes. Sizes and
        // timestamps alone do not distinguish external edits or a sync restore.
        if (guard && !guard->matches(path)) {
            file.cancelWriting();
            guard->conflict = true;
            error = "The destination changed, moved or became unreadable. No file was replaced.";
            return false;
        }
        if (!file.commit()) {
            error = file.errorString();
            return false;
        }
        if (guard) guard->contents = bytes;
        error.clear();
        return true;
    }
};
