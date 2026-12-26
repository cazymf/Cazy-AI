#pragma once

#include "edit_clip.h"
#include <QDialog>

class QBoxLayout;

// Edit a private snapshot. Only return the envelope on acceptance so a
// linked picture, its source, timeline timing and mixer stay untouched.
class GainDialog final : public QDialog {
public:
    GainDialog(const EditClip& clip, qint64 playheadMs, bool muted, QWidget* parent = nullptr);
    QList<EditClip::AudioGainKey> points() const { return draft.audioGainKeys; }
protected:
    void resizeEvent(QResizeEvent* event) override;
private:
    EditClip draft;
    QList<QBoxLayout*> responsiveRows;
};
