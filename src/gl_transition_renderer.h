#pragma once
#include <QImage>
#include <QStringList>
#include <memory>

class GlTransitionRenderer final {
public:
    GlTransitionRenderer();
    ~GlTransitionRenderer();
    static QStringList catalog();
    bool initialize(QString& error);
    QString rendererName() const;
    bool select(const QString& name, QString& error);
    QImage render(const QImage& from, const QImage& to, float progress, QString& error);
private:
    struct State;
    std::unique_ptr<State> state;
};

// Raw RGBA worker entry point. Runs in a separate process from the editor.
int runGlTransitionWorker(const QStringList& arguments);
