#pragma once

#include <QStringList>

struct DirectorMessage {
    static constexpr int maxHistory = 500;
    static constexpr int maxText = 16000;
    static constexpr int maxAttachments = 8;
    static constexpr int maxAttachmentLength = 4096;
    QString role;
    QString text;
    QStringList attachments;

    bool valid() const {
        if ((role != "user" && role != "assistant") || text.isEmpty()
            || text.size() > maxText || attachments.size() > maxAttachments)
            return false;
        for (const auto& path : attachments)
            if (path.isEmpty() || path.size() > maxAttachmentLength) return false;
        return true;
    }

    bool operator==(const DirectorMessage&) const = default;
};
