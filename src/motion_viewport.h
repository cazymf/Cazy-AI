#pragma once

#include <QWidget>
#include <memory>

class MotionViewport : public QWidget {
    Q_OBJECT

public:
    MotionViewport(const QString& folder, QWidget* parent);
    ~MotionViewport() override;
    void loadScene(const QString& relativePath);
    void setClock(qint64 ms, bool playing);

signals:
    void available();
    void unavailable(const QString& reason);

protected:
    bool event(QEvent* event) override;

private:
    struct Browser;
    std::unique_ptr<Browser> browser;
    QString folder;
    QString location;
    qint64 clockMs = 0;
    bool running = false;
    bool ready = false;
    bool initialize();
    bool extractViewer();
    void navigate();
    void resizeBrowser();
};
