#pragma once

#include <QImage>
#include <QWidget>

class QComboBox;
class QLabel;
class QPushButton;

class VideoScopes final : public QWidget {
    Q_OBJECT
public:
    explicit VideoScopes(QWidget* parent = nullptr);

public slots:
    // Pass the composited, display-referred image. No source frame is retained.
    void setFrame(const QImage& displayRgb);
    void clearFrame();

signals:
    void refreshRequested();

private:
    class Plot;
    void updateReadings();

    Plot* plot;
    QComboBox* mode;
    QPushButton *freeze, *refresh;
    QLabel *range, *counts;
};
