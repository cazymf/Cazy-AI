#pragma once

#include "edit_project.h"
#include <QSet>

// An attribute paste deliberately carries no media, audio, timing, fades
// or transitions. A layer index always refers to the copied source stack.
struct AttributePaste {
    bool color = false;
    bool transform = false;
    bool crop = false;
    bool blendMask = false;
    bool inspectorEffect = false;
    bool motionBlur = false;
    QSet<int> layers;
    bool replace = false;
    bool fit = true;

    bool empty() const {
        return !color && !transform && !crop && !blendMask && !inspectorEffect && !motionBlur && layers.isEmpty();
    }
};

bool sameTimelineSource(const EditClip& a, const EditClip& b);
bool pasteClipAttributes(const EditClip& source, EditClip& destination,
                         const AttributePaste& settings, QString& error);
bool pasteSelectedAttributes(EditProject& project, const EditClip& source, const QList<int>& indices,
                             const AttributePaste& settings, int& changed, QString& error);
