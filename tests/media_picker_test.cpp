#include "editor_style.h"
#include "media_picker.h"
#include "video_export.h"

#include <QApplication>
#include <QComboBox>
#include <QElapsedTimer>
#include <QEventLoop>
#include <QFileDialog>
#include <QFileSystemModel>
#include <QListView>
#include <QMenu>
#include <QMouseEvent>
#include <QProcess>
#include <QPointer>
#include <QTemporaryDir>
#include <QThreadPool>
#include <QTimer>
#include <QTreeView>
#include <cstdio>

namespace {
#define PICKER_CHECK(expr) do { if (!(expr)) { \
    std::fprintf(stderr, "Media picker regression at line %d: %s\n", __LINE__, #expr); return false; \
} } while (false)

bool makeClip(const QString& path, const QString& color)
{
    QProcess process;
    process.start(VideoExport::ffmpegExecutable(), {"-nostdin", "-v", "error", "-f", "lavfi",
        "-i", "color=c=" + color + ":s=320x180:r=12:d=1", "-c:v", "mpeg4", "-q:v", "2", path});
    if (process.waitForFinished(10000) && process.exitStatus() == QProcess::NormalExit
        && !process.exitCode()) return true;
    std::fprintf(stderr, "Picker fixture: %s\n", process.readAllStandardError().constData());
    return false;
}

void processFor(int ms)
{
    QEventLoop loop;
    QTimer::singleShot(ms, &loop, &QEventLoop::quit);
    loop.exec();
}

template<class Predicate>
bool waitFor(Predicate ready)
{
    QElapsedTimer timer;
    timer.start();
    do {
        processFor(25);
        if (ready()) return true;
    } while (timer.elapsed() < 8000);
    return false;
}

// Check what was actually painted before Open, including scaling on high-DPI screens.
// A filename, an icon or a decoded image detached from the active view cannot pass.
bool showsFrame(QAbstractItemView* view, const QModelIndex& index, QColor expected)
{
    if (!view->isVisible() || !index.isValid() || view->rootIndex() != index.parent()) return false;
    const QRect item = view->visualRect(index);
    if (item.isEmpty()) return false;
    auto point = item.center();
    if (qobject_cast<QTreeView*>(view)) point.setX(item.left() + 32);
    const QRect area(point - QPoint(12, 6), QSize(24, 12));
    if (!view->viewport()->rect().contains(area)) return false;
    const QImage tile = view->viewport()->grab(area).toImage();
    if (tile.isNull()) return false;
    for (const int x : {2, tile.width()/2, tile.width()-3}) {
        const QColor seen = tile.pixelColor(x, tile.height()/2);
        if (qAbs(seen.red() - expected.red()) > 60 || qAbs(seen.green() - expected.green()) > 60
            || qAbs(seen.blue() - expected.blue()) > 60) return false;
    }
    return true;
}

void click(QListView* grid, const QModelIndex& index, Qt::KeyboardModifiers modifiers = {})
{
    auto* target = grid->viewport();
    const auto point = grid->visualRect(index).center();
    for (auto kind : {QEvent::MouseButtonPress, QEvent::MouseButtonRelease}) {
        QMouseEvent event(kind, point, target->mapToGlobal(point), Qt::LeftButton,
                          kind == QEvent::MouseButtonPress ? Qt::LeftButton : Qt::NoButton, modifiers);
        QApplication::sendEvent(target, &event);
    }
}

void screenshot(QFileDialog* picker, const QString& name)
{
    const auto folder = qEnvironmentVariable("CAZY_TEST_SCREENSHOTS");
    if (!folder.isEmpty()) picker->grab().save(QDir(folder).filePath(name + ".png"));
}

bool browse(QFileDialog* picker, const QString& first, const QString& second, const QString& still)
{
    auto* grid = picker->findChild<QListView*>("listView");
    auto* details = picker->findChild<QTreeView*>("treeView");
    auto* view = picker->findChild<QComboBox*>("mediaPickerView");
    PICKER_CHECK(grid && details && view && view->currentIndex() == 2);
    auto* files = qobject_cast<QFileSystemModel*>(grid->model());
    PICKER_CHECK(files && grid->viewMode() == QListView::IconMode && grid->isWrapping());
    picker->resize(1150, 740);
    PICKER_CHECK(waitFor([&] { return showsFrame(grid, files->index(first), Qt::red); }));
    const auto initialWidth = grid->visualRect(files->index(first)).width();
    PICKER_CHECK(initialWidth >= 180);
    screenshot(picker, "picker-large");

    // Qt creates its menu on demand and may enter a nested event loop.
    QObject menuOwner;
    bool menuFound = false;
    QTimer::singleShot(50, &menuOwner, [&] {
        if (auto* menu = qobject_cast<QMenu*>(QApplication::activePopupWidget())) {
            if (auto* action = menu->findChild<QAction*>("mediaPickerView4")) {
                menuFound = true;
                action->trigger();
            }
            menu->close();
        }
    });
    grid->customContextMenuRequested(grid->visualRect(files->index(first)).center());
    PICKER_CHECK(waitFor([&] { return menuFound && view->currentIndex() == 4
                                      && showsFrame(details, files->index(first), Qt::red); }));
    screenshot(picker, "picker-details");
    view->setCurrentIndex(3);
    PICKER_CHECK(waitFor([&] { return grid->visualRect(files->index(first)).width() > initialWidth
                                      && showsFrame(grid, files->index(first), Qt::red); }));

    // Identical basenames, different pictures. Queued results from the previous
    // directory must never replace the currently displayed file.
    for (int turn = 0; turn < 9; ++turn) {
        picker->setDirectory(QFileInfo(turn % 2 ? first : second).absolutePath());
        processFor(5);
    }
    PICKER_CHECK(waitFor([&] { return showsFrame(grid, files->index(second), Qt::blue)
                                      && showsFrame(grid, files->index(still), Qt::green); }));
    PICKER_CHECK(QThreadPool::globalInstance()->waitForDone(5000));
    processFor(25);
    PICKER_CHECK(showsFrame(grid, files->index(second), Qt::blue));
    click(grid, files->index(second));
    click(grid, files->index(still), Qt::ControlModifier);
    const QStringList expected{second, still};
    PICKER_CHECK(picker->selectedFiles() == expected);
    view->setCurrentIndex(4);
    PICKER_CHECK(details->isVisible() && picker->selectedFiles() == expected);
    view->setCurrentIndex(3);
    PICKER_CHECK(grid->isVisible() && picker->selectedFiles() == expected);
    screenshot(picker, "picker-selected");
    return true;
}

// The views and their viewports receive Destroy events in different
// orders. Require the shared event filter to have expired before either
// view tears down, even when a stale pointer happens to read valid memory.
bool watchClose(QFileDialog* picker, QObject* observer, int& safeViews)
{
    QPointer<QObject> controls = picker->findChild<QObject*>("mediaPickerControls");
    if (!controls) return false;
    for (const auto* name : {"listView", "treeView"}) {
        auto* view = picker->findChild<QAbstractItemView*>(name);
        if (!view) return false;
        QObject::connect(view, &QObject::destroyed, observer, [controls, &safeViews] {
            if (!controls) ++safeViews;
        });
    }
    return true;
}

bool exercise(const QTemporaryDir& folder)
{
    const QString first = folder.filePath("same name.mp4");
    const QString second = folder.filePath("other/same name.mp4");
    const QString still = folder.filePath("other/still image.png");
    PICKER_CHECK(QDir(folder.path()).mkdir("other"));
    PICKER_CHECK(makeClip(first, "red") && makeClip(second, "blue"));
    QImage image(320, 180, QImage::Format_RGB32);
    image.fill(Qt::green);
    PICKER_CHECK(image.save(still));

    const auto filters = QStringLiteral("Media (*.mp4 *.png);;All files (*)");
    bool accepted = false;
    int safeViews = 0;
    QObject owner;
    QTimer::singleShot(0, &owner, [&] {
        auto* picker = qobject_cast<QFileDialog*>(QApplication::activeModalWidget());
        if (!picker) return;
        if (!watchClose(picker, &owner, safeViews)) {
            picker->reject();
            return;
        }
        accepted = browse(picker, first, second, still);
        if (accepted) static_cast<QDialog*>(picker)->accept();
        if (picker->isVisible()) picker->reject();
    });
    const auto selected = pickMediaFiles(nullptr, "Import media", folder.path(), filters, true);
    const QStringList expected{second, still};
    PICKER_CHECK(accepted && selected == expected);
    PICKER_CHECK(safeViews == 2);

    bool reopened = false;
    QTimer::singleShot(0, &owner, [&] {
        auto* picker = qobject_cast<QFileDialog*>(QApplication::activeModalWidget());
        if (!picker) return;
        if (!watchClose(picker, &owner, safeViews)) {
            picker->reject();
            return;
        }
        auto* view = picker->findChild<QComboBox*>("mediaPickerView");
        reopened = view && view->currentIndex() == 3 && picker->fileMode() == QFileDialog::ExistingFile
            && picker->selectedFiles() == QStringList{first};
        picker->reject();
    });
    const auto cancelled = pickMediaFiles(nullptr, "Choose source", first, filters, false);
    PICKER_CHECK(reopened && cancelled.isEmpty());
    PICKER_CHECK(safeViews == 4);
    return true;
}
}

int mediaPickerTest()
{
    EditorStyle::apply(*qApp);
    QTemporaryDir folder;
    const bool success = folder.isValid() && exercise(folder);
    const bool drained = QThreadPool::globalInstance()->waitForDone(10000);
    return success && drained ? 0 : 1;
}
