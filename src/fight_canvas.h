#pragma once

#include <QJsonArray>
#include <QJsonObject>
#include <QWidget>

class FightCanvas final : public QWidget {
public:
    explicit FightCanvas(QWidget* parent = nullptr);
    void setMotion(const QJsonObject& data);
    void setAccents(const QJsonObject& plan, const QJsonObject& settings);
    void setRigDrift(const QJsonArray& mm);
    QJsonArray timelineBeats() const;
    void setFrame(int position);
    void setView(int mode);
    void setTrails(bool visible);
    void clear(const QString& message);
protected:
    void paintEvent(QPaintEvent*) override;
private:
    QJsonArray poses, cameras, contacts, shots, rigDrift, accentBeats;
    QString impactStyle;
    double accentLevel = 0.;
    int accentFps = 0;
    QJsonObject fixed;
    int frame = 0;
    int view = 0;
    bool trails = false;
    QString hint;
};

class FightStrip final : public QWidget {
    Q_OBJECT
public:
    explicit FightStrip(QWidget* parent = nullptr);
    void setPlan(const QJsonObject& value, int focus);
    void setPlayhead(int frame);
    QPointF handle(int index) const;
signals:
    void selected(int index);
    void scrubbed(int frame);
    void retimed(int index, int frame);
protected:
    void paintEvent(QPaintEvent*) override;
    void mousePressEvent(QMouseEvent*) override;
    void mouseMoveEvent(QMouseEvent*) override;
    void mouseReleaseEvent(QMouseEvent*) override;
    void wheelEvent(QWheelEvent*) override;
    void keyPressEvent(QKeyEvent*) override;
private:
    double xAt(int frame) const;
    int timeAt(double x) const;
    int nearest(QPointF point) const;
    void reveal(int frame);
    int total = 1, count = 1, offset = 0, fps = 30;
    int cursor = 0, selectedIndex = 0, dragging = -1, ghost = -1;
    bool scrubbing = false;
    QJsonArray beats;
};
