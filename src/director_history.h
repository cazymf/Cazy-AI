#pragma once

#include <QStringList>

struct DirectorMessage {
    static constexpr int maxHistory = 500;
    static constexpr int maxText = 16000;
    static constexpr int maxAttachments = 8;
    QString role;
    QString text;
    QStringList attachments;

    bool operator==(const DirectorMessage&) const = default;
};
