#pragma once

#include "edit_clip.h"

#include <QDialog>

class EffectInputView;
class VideoExport;

// Select a static origin in the image that enters a radial effect. Passing
// clip.creativeEffects.size() targets an effect about to be appended.
class EffectCenterDialog final : public QDialog {
public:
    EffectCenterDialog(const EditClip& clip, int beforeLayer, qint64 localMs, const ProjectCanvas& canvas,
                       QPointF center, QWidget* parent = nullptr);
    QPointF center() const;

private:
    void done(int result) override;
    EffectInputView* view;
    VideoExport* renderer;
};
