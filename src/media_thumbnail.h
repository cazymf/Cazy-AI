#pragma once

#include <QImage>

bool isThumbnailMedia(const QString& path);

// Called only on a worker thread. An unreadable file returns a null image.
QImage mediaThumbnail(const QString& path, const QSize& bounds);
