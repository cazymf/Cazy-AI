#pragma once

#include <QFileInfo>
#include <QStringList>

inline bool isStillImage(const QString& path)
{
    static const QStringList formats{"jpg", "jpeg", "png", "bmp", "webp"};
    return formats.contains(QFileInfo(path).suffix().toLower());
}
