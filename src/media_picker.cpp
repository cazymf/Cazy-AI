#include "media_picker.h"
#include "editor_style.h"
#include "media_thumbnail.h"
#include "media_types.h"

#include <QApplication>
#include <QCache>
#include <QChildEvent>
#include <QComboBox>
#include <QDateTime>
#include <QDialogButtonBox>
#include <QDir>
#include <QFileInfo>
#include <QFileDialog>
#include <QFileSystemModel>
#include <QFutureWatcher>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QHelpEvent>
#include <QListView>
#include <QMenu>
#include <QPainter>
#include <QPainterPath>
#include <QPushButton>
#include <QScreen>
#include <QSettings>
#include <QStyle>
#include <QSet>
#include <QStyledItemDelegate>
#include <QTimer>
#include <QToolButton>
#include <QToolTip>
#include <QTreeView>
#include <QWheelEvent>
#include <QtConcurrentRun>
#include <cmath>
#include <optional>

namespace {
using Symbol = EditorStyle::Symbol;
constexpr auto viewKey = "mediaPicker/view";
constexpr auto sortKey = "mediaPicker/sort";
constexpr int large = 2, details = 4;
constexpr int widths[] = {136, 172, 244, 410};

// The dialog's own QFileSystemModel provides cached metadata. Never open files in paint().
// Only the visible indices can become jobs. Each worker owns just a path and size so
// switching folders or closing the dialog doesn't wait for, or invalidate, a decoder.
class Previews final : public QObject {
    struct Stamp {
        qint64 bytes;
        QDateTime modified;
        bool operator==(const Stamp&) const = default;
    };
    struct Preview {
        QImage image;
        Stamp stamp;
        int width;
    };

public:
    Previews(QListView* list, QTreeView* tree, QFileSystemModel* model)
        : QObject(list), grid(list), table(tree), files(model)
    {
        schedule.setSingleShot(true);
        connect(&schedule, &QTimer::timeout, this, &Previews::dispatch);
        connect(files, &QFileSystemModel::rootPathChanged, this, [this] { queue.clear(); });
    }

    QSize cell{244, 170};
    int columns = 1;

private:
    QAbstractItemView* activeView() const
    {
        if (table->isVisible()) return table;
        return grid;
    }

    int decodeWidth() const
    {
        const auto pixels = (table->isVisible() ? 64 : cell.width()-16) * grid->devicePixelRatioF();
        const int ideal = pixels <= 192 ? 192 : pixels <= 320 ? 320 : pixels <= 480 ? 480 : 640;
        // A very large monitor can fit hundreds of small cards. Keep every visible
        // picture in cache, even after switching from the larger sizes.
        const int visible = columns * (grid->viewport()->height()/cell.height() + 2);
        const int limit = int(std::sqrt(double(cache.maxCost()) / (3 * visible)));
        return qMin(ideal, qMax(96, limit - limit%16));
    }

    Stamp stamp(const QModelIndex& index) const
    {
        return {files->size(index), files->lastModified(index)};
    }

public:
    const QImage* image(const QModelIndex& index)
    {
        const auto path = files->filePath(index);
        auto* cached = cache.object(path);
        if (cached && cached->stamp != stamp(index)) {
            cache.remove(path);
            cached = nullptr;
        }
        if ((!cached || (!cached->image.isNull() && cached->width < decodeWidth()))
            && !running.contains(path) && !queue.contains(index)) {
            if (queue.size() >= 2048) queue.removeFirst();
            queue.append(index);
            if (running.size() < 2 && !schedule.isActive()) schedule.start(0);
        }
        return cached ? &cached->image : nullptr;
    }

private:
    void dispatch()
    {
        while (!queue.isEmpty() && running.size() < 2) {
            const auto index = queue.takeFirst();
            auto* view = activeView();
            if (!index.isValid() || !view->isVisible() || index.parent() != view->rootIndex()
                || !view->visualRect(index).intersects(view->viewport()->rect())) continue;
            const auto path = files->filePath(index);
            if (running.contains(path) || files->isDir(index) || !isThumbnailMedia(path)
                || !index.flags().testFlag(Qt::ItemIsEnabled)) continue;
            const auto updated = stamp(index);
            const int width = decodeWidth();
            auto* worker = new QFutureWatcher<QImage>(this);
            running.insert(path);
            connect(worker, &QFutureWatcher<QImage>::finished, this, [this, worker, index, path, updated, width] {
                running.remove(path);
                worker->deleteLater();
                auto* target = activeView();
                if (index.isValid() && index.parent() == target->rootIndex()
                    && path == files->filePath(index) && updated == stamp(index)) {
                    auto image = worker->result();
                    const auto cost = qMax<qsizetype>(4096, image.sizeInBytes());
                    cache.insert(path, new Preview{std::move(image), updated, width}, cost);
                    target->viewport()->update(target->visualRect(index));
                } else {
                    target->viewport()->update();
                }
                dispatch();
            });
            worker->setFuture(QtConcurrent::run([path, width] {
                return mediaThumbnail(path, QSize(width, width*9/16));
            }));
        }
    }

    QListView* grid;
    QTreeView* table;
    QFileSystemModel* files;
    QSet<QString> running;
    QCache<QString, Preview> cache{64 * 1024 * 1024};
    QList<QPersistentModelIndex> queue;
    QTimer schedule;
};

class DetailIcons final : public QStyledItemDelegate {
public:
    DetailIcons(QTreeView* tree, QFileSystemModel* model, Previews* source)
        : QStyledItemDelegate(tree), files(model), previews(source) {}

    QSize sizeHint(const QStyleOptionViewItem& option, const QModelIndex& index) const override
    {
        return QStyledItemDelegate::sizeHint(option, index).expandedTo({0, 42});
    }

    void paint(QPainter* painter, const QStyleOptionViewItem& option, const QModelIndex& index) const override
    {
        QStyleOptionViewItem row(option);
        initStyleOption(&row, index);
        row.decorationSize = {64, 36};
        if (row.state.testFlag(QStyle::State_Enabled) && !files->isDir(index)
            && isThumbnailMedia(files->filePath(index))) {
            if (const auto* frame = previews->image(index); frame && !frame->isNull()) {
                row.features |= QStyleOptionViewItem::HasDecoration;
                row.icon = QIcon(QPixmap::fromImage(frame->scaled(row.decorationSize, Qt::KeepAspectRatio,
                                                                 Qt::SmoothTransformation)));
            }
        }
        const auto* style = row.widget ? row.widget->style() : QApplication::style();
        style->drawControl(QStyle::CE_ItemViewItem, &row, painter, row.widget);
    }

private:
    QFileSystemModel* files;
    Previews* previews;
};

class MediaTiles final : public QStyledItemDelegate {
public:
    MediaTiles(QListView* list, QFileSystemModel* model, Previews* source)
        : QStyledItemDelegate(list), files(model), previews(source) {}

    QSize sizeHint(const QStyleOptionViewItem& option, const QModelIndex& index) const override
    {
        const auto size = previews->cell;
        if (!files->isDir(index)) return size;
        // Fill the last partial row of folders so the first tall preview starts a fresh row.
        const int row = index.row() - index.row() % previews->columns;
        int count = previews->columns;
        if (files->isDir(index.siblingAtRow(row))) {
            while (count > 1) {
                const auto last = index.siblingAtRow(row + count - 1);
                if (last.isValid() && files->isDir(last)) break;
                --count;
            }
        }
        return {size.width() * previews->columns / count, qMax(50, option.fontMetrics.height()+24)};
    }

    bool helpEvent(QHelpEvent* event, QAbstractItemView* list, const QStyleOptionViewItem& option,
                   const QModelIndex& index) override
    {
        if (event->type() != QEvent::ToolTip)
            return QStyledItemDelegate::helpEvent(event, list, option, index);
        QToolTip::showText(event->globalPos(), QDir::toNativeSeparators(files->filePath(index)), list->viewport());
        return true;
    }

    void paint(QPainter* painter, const QStyleOptionViewItem& option, const QModelIndex& index) const override
    {
        const bool enabled = option.state.testFlag(QStyle::State_Enabled);
        const bool selected = option.state.testFlag(QStyle::State_Selected);
        const bool hover = option.state.testFlag(QStyle::State_MouseOver);
        const bool focused = option.state.testFlag(QStyle::State_HasFocus);
        const bool folder = files->isDir(index);
        const QString path = files->filePath(index);
        const bool visual = !folder && enabled && isThumbnailMedia(path);
        const auto* preview = visual ? previews->image(index) : nullptr;

        painter->save();
        if (!enabled) painter->setOpacity(.5);
        painter->setRenderHint(QPainter::Antialiasing);
        const auto card = option.rect.adjusted(4, 4, -4, -4);
        painter->setBrush(QColor(selected ? "#1A3934" : hover ? "#252D35" : "#191E26"));
        painter->setPen(QPen(QColor(selected ? "#57E3BF" : focused ? "#B2C4D3" :
                                   hover ? "#546674" : "#272E37"), selected ? 2 : 1));
        painter->drawRoundedRect(card, 7, 7);
        if (folder) {
            const int side = qMin(28, card.height()-8);
            QRect glyph(0, 0, side, side);
            glyph.moveCenter(QPoint(card.left()+side/2+8, card.center().y()));
            files->fileIcon(index).paint(painter, glyph);
            drawLabel(painter, option, index, card.adjusted(side + 14, 0, -8, 0));
            painter->restore();
            return;
        }
        const auto photo = card.adjusted(4, 4, -4, -option.fontMetrics.height() - 12);
        painter->setPen(Qt::NoPen);
        painter->setBrush(QColor("#0B0E12"));
        painter->drawRoundedRect(photo, 5, 5);
        if (preview && !preview->isNull()) {
            painter->save();
            QPainterPath clip;
            clip.addRoundedRect(photo, 5, 5);
            painter->setClipPath(clip, Qt::IntersectClip);
            painter->setRenderHint(QPainter::SmoothPixmapTransform);
            QRect fit(QPoint{}, preview->size().scaled(photo.size(), Qt::KeepAspectRatio));
            fit.moveCenter(photo.center());
            painter->drawImage(fit, *preview);
            painter->restore();
        } else {
            const auto icon = !visual ? Symbol::Media :
                isStillImage(path) ? Symbol::Image : Symbol::Video;
            const int edge = qBound(18, photo.height()/3, 46);
            const QString caption = !visual ? QFileInfo(path).suffix().toUpper() :
                preview ? tr("No preview") : tr("Loading…");
            QRect glyph(0, 0, edge, edge);
            glyph.moveCenter(photo.center() - QPoint(0, caption.isEmpty() ? 0 : option.fontMetrics.height()/2 + 3));
            EditorStyle::icon(icon).paint(painter, glyph);
            painter->setPen(QColor("#AAB3C2"));
            painter->drawText(photo.adjusted(4, glyph.bottom()+3-photo.top(), -4, -1),
                              Qt::AlignHCenter | Qt::AlignTop,
                              option.fontMetrics.elidedText(caption, Qt::ElideRight, photo.width()-8));
        }
        if (selected) {
            painter->setBrush(QColor("#57E3BF"));
            painter->setPen(Qt::NoPen);
            const QRect check(photo.right()-24, photo.top()+5, 20, 20);
            painter->drawEllipse(check);
            EditorStyle::icon(Symbol::Check, true).paint(painter, check.adjusted(2,2,-2,-2));
        }
        const auto label = card.adjusted(9, photo.bottom()+1-card.top(), -9, 0);
        drawLabel(painter, option, index, label);
        painter->restore();
    }

private:
    static void drawLabel(QPainter* painter, const QStyleOptionViewItem& option,
                          const QModelIndex& index, const QRect& label)
    {
        painter->setPen(QColor(option.state.testFlag(QStyle::State_Selected) ? "#ACF9E4" : "#E3E8F0"));
        painter->drawText(label, Qt::AlignLeft | Qt::AlignVCenter,
            option.fontMetrics.elidedText(index.data().toString(), Qt::ElideMiddle, label.width()));
    }

    QFileSystemModel* files;
    Previews* previews;
};

// The two views share Qt’s selection model. Keep the file dialog in charge of
// folders, back/forward history, filename completion, file filters and multi-selection.
class PickerControls final : public QObject {
public:
    PickerControls(QFileDialog* picker, QListView* list, QTreeView* tree, QHBoxLayout* toolbar,
                   Previews* source)
        : QObject(picker), dialog(picker), grid(list), table(tree), choice(new QComboBox(picker)), previews(source)
    {
        setObjectName("mediaPickerControls");
        grid->setViewMode(QListView::IconMode);
        grid->setFlow(QListView::LeftToRight);
        grid->setWrapping(true);
        grid->setMovement(QListView::Static);
        grid->setResizeMode(QListView::Adjust);
        grid->setUniformItemSizes(false);
        grid->setMouseTracking(true);
        grid->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
        grid->setVerticalScrollMode(QAbstractItemView::ScrollPerPixel);
        grid->setVerticalScrollBarPolicy(Qt::ScrollBarAlwaysOn);
        grid->setSelectionRectVisible(true);

        for (const auto* name : {"listModeButton", "detailModeButton"})
            if (auto* button = dialog->findChild<QToolButton*>(name)) button->hide();
        addSorting(toolbar);
        choice->setObjectName("mediaPickerView");
        choice->setAccessibleName(tr("Thumbnail size or Details"));
        choice->setToolTip(tr("Change view here, right-click a file or use Ctrl + mouse wheel"));
        choice->addItems({tr("Small thumbnails"), tr("Medium thumbnails"), tr("Large thumbnails"),
                          tr("Extra large thumbnails"), tr("Details")});
        choice->setSizeAdjustPolicy(QComboBox::AdjustToContents);
        toolbar->addWidget(choice);
        choice->setCurrentIndex(qBound(0, QSettings().value(viewKey, large).toInt(), details));
        connect(choice, &QComboBox::currentIndexChanged, this, &PickerControls::applyView);
        grid->installEventFilter(this);
        table->installEventFilter(this);
        grid->viewport()->installEventFilter(this);
        table->viewport()->installEventFilter(this);
        applyView(choice->currentIndex());
    }

private:
    void addSorting(QHBoxLayout* toolbar)
    {
        auto* sort = new QComboBox(dialog);
        sort->setObjectName("mediaPickerSort");
        sort->setAccessibleName(tr("Sort files"));
        sort->setToolTip(tr("Sort files"));
        sort->addItems({tr("Name A–Z"), tr("Name Z–A"), tr("Smallest first"), tr("Largest first"),
                        tr("Type A–Z"), tr("Type Z–A"), tr("Oldest first"), tr("Newest first")});
        auto* header = table->header();
        connect(header, &QHeaderView::sortIndicatorChanged, sort, [sort](int column, Qt::SortOrder order) {
            sort->setCurrentIndex(column * 2 + int(order == Qt::DescendingOrder));
        });
        const auto apply = [this](int index) {
            table->sortByColumn(index/2, index%2 ? Qt::DescendingOrder : Qt::AscendingOrder);
        };
        connect(sort, &QComboBox::activated, this, apply);
        sort->setCurrentIndex(qBound(0, QSettings().value(sortKey, 0).toInt(), sort->count()-1));
        apply(sort->currentIndex());
        toolbar->addWidget(sort);
        EditorStyle::watchWidth(dialog, [sort](int width) { sort->setVisible(width >= 805); });
    }

    void fitColumns()
    {
        if (choice->currentIndex() < 0 || choice->currentIndex() >= details) return;
        const int width = qMax(1, grid->viewport()->width()-2);
        const int target = widths[choice->currentIndex()];
        const int columns = qMax(1, qRound(double(width)/target));
        const int cell = qMax(96, width / columns);
        const QSize size(cell, (cell-16)*9/16 + grid->fontMetrics().height()+24);
        if (size != previews->cell || columns != previews->columns) {
            previews->columns = columns;
            previews->cell = size;
            grid->doItemsLayout();
        }
    }

    void applyView(int mode)
    {
        const auto* previous = activeView();
        if (!anchor.isValid()) {
            const auto current = previous->currentIndex();
            if (current.isValid() && previous->visualRect(current).intersects(previous->viewport()->rect()))
                anchor = current;
            else
                anchor = previous->indexAt(QPoint(15, 15));
        }
        dialog->setViewMode(mode == details ? QFileDialog::Detail : QFileDialog::List);
        fitColumns();
        const QPersistentModelIndex target = anchor.sibling(anchor.row(), 0);
        anchor = QPersistentModelIndex{};
        QTimer::singleShot(0, this, [this, target, mode] {
            auto* view = activeView();
            if (choice->currentIndex() == mode && target.isValid() && target.parent() == view->rootIndex())
                view->scrollTo(target, QAbstractItemView::EnsureVisible);
        });
    }

    QAbstractItemView* activeView() const
    {
        if (dialog->viewMode() == QFileDialog::Detail) return table;
        return grid;
    }

    bool eventFilter(QObject* object, QEvent* event) override
    {
        if (event->type() == QEvent::Resize && object == grid->viewport()) fitColumns();
        if (event->type() == QEvent::Wheel) {
            auto* wheel = static_cast<QWheelEvent*>(event);
            const auto delta = wheel->angleDelta().y();
            if (delta && wheel->modifiers().testFlag(Qt::ControlModifier)) {
                const int index = choice->currentIndex();
                const int next = index == details ? large : qBound(0, index + (delta > 0 ? 1 : -1), details-1);
                if (next != index) {
                    anchor = activeView()->indexAt(wheel->position().toPoint());
                    choice->setCurrentIndex(next);
                }
                wheel->accept();
                return true;
            }
        }
        // Qt 6.8 builds the file context menu on demand as a child of the active view.
        // Prepend the same choices without replacing the built-in file actions.
        if (event->type() == QEvent::ChildPolished && (object == grid || object == table)) {
            auto* menu = qobject_cast<QMenu*>(static_cast<QChildEvent*>(event)->child());
            if (menu && menu->objectName().isEmpty()) {
                menu->setObjectName("mediaPickerMenu");
                auto* separator = menu->insertSeparator(menu->actions().value(0));
                for (int i = 0; i < choice->count(); ++i) {
                    auto* action = new QAction(choice->itemText(i), menu);
                    action->setObjectName(QString("mediaPickerView%1").arg(i));
                    action->setCheckable(true);
                    action->setChecked(i == choice->currentIndex());
                    connect(action, &QAction::triggered, this, [this, i] { choice->setCurrentIndex(i); });
                    menu->insertAction(separator, action);
                }
            }
        }
        return false;
    }

    QFileDialog* dialog;
    QListView* grid;
    QTreeView* table;
    QComboBox* choice;
    Previews* previews;
    QPersistentModelIndex anchor;
};
}

QStringList pickMediaFiles(QWidget* parent, const QString& title, const QString& initial,
                           const QString& filters, bool multiple)
{
    QFileDialog dialog(parent, title, initial, filters);
    dialog.setOption(QFileDialog::DontUseNativeDialog);
    dialog.setObjectName("mediaPicker");
    dialog.setFileMode(multiple ? QFileDialog::ExistingFiles : QFileDialog::ExistingFile);
    dialog.setAcceptMode(QFileDialog::AcceptOpen);

    // These widget names belong to the bundled Qt file dialog. If the layout changes
    // on a future platform, keep the normal picker usable.
    auto* grid = dialog.findChild<QListView*>("listView");
    auto* table = dialog.findChild<QTreeView*>("treeView");
    auto* toolbar = dialog.findChild<QHBoxLayout*>("hboxLayout");
    auto* files = grid ? qobject_cast<QFileSystemModel*>(grid->model()) : nullptr;
    const auto original = dialog.viewMode();
    const auto originalHeader = table ? table->header()->saveState() : QByteArray{};
    std::optional<PickerControls> controls;
    if (files && table && toolbar) {
        table->header()->setSectionResizeMode(0, QHeaderView::Stretch);
        table->setColumnWidth(1, 92);
        table->setColumnWidth(2, 130);
        table->setColumnWidth(3, 160);
        auto* previews = new Previews(grid, table, files);
        grid->setItemDelegate(new MediaTiles(grid, files, previews));
        table->setItemDelegateForColumn(0, new DetailIcons(table, files, previews));
        controls.emplace(&dialog, grid, table, toolbar, previews);
        if (auto* actions = dialog.findChild<QDialogButtonBox*>()) {
            if (auto* open = actions->button(QDialogButtonBox::Open)) {
                open->setProperty("primary", true);
                open->setMinimumWidth(86);
                open->style()->unpolish(open);
                open->style()->polish(open);
            }
        }
        const auto* screen = parent ? parent->screen() : QApplication::primaryScreen();
        QSize size(1220, 790);
        if (screen) size = size.boundedTo(screen->availableGeometry().size() - QSize(48, 80));
        dialog.resize(size);
    }
    const bool accepted = dialog.exec() == QDialog::Accepted;
    // The filter observes both views and their viewports. Qt may destroy
    // the grid before it sends the table's final events. Retire the filter,
    // its queued scroll and menu callbacks while both views still exist.
    controls.reset();
    const auto result = accepted ? dialog.selectedFiles() : QStringList{};
    if (auto* choice = dialog.findChild<QComboBox*>("mediaPickerView")) {
        QSettings().setValue(viewKey, choice->currentIndex());
        if (auto* sort = dialog.findChild<QComboBox*>("mediaPickerSort"))
            QSettings().setValue(sortKey, sort->currentIndex());
        table->header()->restoreState(originalHeader);
        dialog.setViewMode(original);
    }
    return result;
}
