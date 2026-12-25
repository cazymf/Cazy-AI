#include "import_browser.h"
#include "edit_project.h"
#include "editor_style.h"
#include "media_types.h"
#include "preview_monitor.h"
#include "sequence_preview.h"
#include "storage_paths.h"

#include <QCache>
#include <QComboBox>
#include <QDialog>
#include <QDir>
#include <QFileInfo>
#include <QFutureWatcher>
#include <QImageReader>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QPainter>
#include <QPainterPath>
#include <QPushButton>
#include <QSignalBlocker>
#include <QSlider>
#include <QSplitter>
#include <QStyle>
#include <QStyledItemDelegate>
#include <QTimer>
#include <QVBoxLayout>
#include <QtConcurrentRun>
#ifdef Q_OS_WIN
#include <shobjidl.h>
#endif

namespace {
class ImportName final : public QLabel {
public:
    explicit ImportName(QWidget* parent) : QLabel(parent)
    {
        setObjectName("importFileName");
        setTextFormat(Qt::PlainText);
        setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Preferred);
    }

    void setCaption(const QString& text)
    {
        fullText = text;
        setAccessibleName(fullText);
        setToolTip(fullText);
        updateText();
    }

protected:
    void resizeEvent(QResizeEvent* event) override
    {
        QLabel::resizeEvent(event);
        updateText();
    }

private:
    QString fullText;
    void updateText()
    {
        setText(fontMetrics().elidedText(fullText, Qt::ElideMiddle, contentsRect().width()));
    }
};

QImage thumbnail(QString path)
{
    QImageReader image(path);
    if (image.canRead()) {
        image.setAutoTransform(true);
        image.setScaledSize(image.size().scaled(240, 144, Qt::KeepAspectRatio));
        return image.read();
    }
#ifdef Q_OS_WIN
    const HRESULT init = CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
    IShellItemImageFactory* factory = nullptr;
    const auto native = QDir::toNativeSeparators(path).toStdWString();
    QImage result;
    if (SUCCEEDED(SHCreateItemFromParsingName(native.c_str(), nullptr, IID_PPV_ARGS(&factory)))) {
        HBITMAP bitmap = nullptr;
        if (SUCCEEDED(factory->GetImage({240, 144}, SIIGBF_THUMBNAILONLY, &bitmap))) {
            result = QImage::fromHBITMAP(bitmap);
            DeleteObject(bitmap);
        }
        factory->Release();
    }
    if (SUCCEEDED(init)) CoUninitialize();
    return result;
#else
    return {};
#endif
}

enum MediaKind { All, Video, Image, Audio, Unused, Other };
enum { KindRole = Qt::UserRole + 1, UsageRole };
int mediaKind(const QString& path)
{
    static const QStringList audio{"wav","mp3","m4a","aac","flac","ogg","opus","wma","aiff"};
    static const QStringList video{"mp4","mov","mkv","avi","m4v","webm","mts","m2ts","mpeg","mpg","wmv"};
    const auto suffix = QFileInfo(path).suffix().toLower();
    return isStillImage(path) ? Image : audio.contains(suffix) ? Audio : video.contains(suffix) ? Video : Other;
}

// Request only painted entries. The worker never captures a QWidget or a
// project. Scrolling, relinking or closing a project can retire any request.
class MediaRows final : public QStyledItemDelegate {
    struct Thumbnail { QImage image; PreviewFileStamp file; };
    struct Cached { QPixmap pixmap; PreviewFileStamp file; };
public:
    explicit MediaRows(QListWidget* list) : QStyledItemDelegate(list), view(list)
    {
        pending.setSingleShot(true);
        connect(&pending,&QTimer::timeout,this,&MediaRows::next);
        connect(&job,&QFutureWatcher<QImage>::finished,this,[this] {
            if (active.isValid() && version == generation) {
                const auto result = job.result();
                const auto path = active.data(Qt::UserRole).toString();
                cache.insert(path,new Cached{QPixmap::fromImage(result.image),result.file});
                view->viewport()->update(view->visualRect(active));
            } else if (active.isValid()) {
                view->viewport()->update(view->visualRect(active));
            }
            active = QPersistentModelIndex{};
            decoding = false;
            next();
        });
    }

    void reset()
    {
        ++generation;
        waiting.clear();
        cache.clear();
        view->viewport()->update();
    }
    void validate(const QString& path, const PreviewFileStamp& media)
    {
        if (active.isValid() && active.data(Qt::UserRole).toString() == path)
            ++generation;
        if (const auto* cached = cache.object(path); cached && cached->file != media) {
            cache.remove(path);
            view->viewport()->update();
        }
    }
    QSize sizeHint(const QStyleOptionViewItem& option, const QModelIndex&) const override
    {
        return {136,qMax(55,option.fontMetrics.height()*2+16)};
    }
    void paint(QPainter* p, const QStyleOptionViewItem& option, const QModelIndex& idx) const override
    {
        const int kind = idx.data(KindRole).toInt();
        const auto path = idx.data(Qt::UserRole).toString();
        const auto* cached = cache.object(path);
        const auto* photo = cached ? &cached->pixmap : nullptr;
        if (!photo && kind != Audio && active != idx && !waiting.contains(idx)) {
            if (waiting.size() >= 64) waiting.removeFirst();
            waiting.append(idx);
            if (!decoding && !pending.isActive()) pending.start(0);
        }
        p->save();
        const bool selected = option.state.testFlag(QStyle::State_Selected);
        const bool hover = option.state.testFlag(QStyle::State_MouseOver);
        const auto row = option.rect.adjusted(3,2,-3,-2);
        p->setRenderHint(QPainter::Antialiasing);
        p->setPen(Qt::NoPen);
        if (hover || selected) {
            p->setBrush(QColor(selected ? "#1A3936" : "#20252E"));
            p->drawRoundedRect(row,5,5);
        }
        const int width = row.width() > 223 ? 64 : 46;
        const QRect target(row.left()+6,row.center().y()-18,width,36);
        p->setBrush(QColor("#222832"));
        p->drawRoundedRect(target,4,4);
        if (photo && !photo->isNull()) {
            p->save();
            QPainterPath mask;
            mask.addRoundedRect(target,4,4);
            p->setClipPath(mask,Qt::IntersectClip);
            p->setRenderHint(QPainter::SmoothPixmapTransform);
            QRect fit(QPoint{},photo->size().scaled(target.size(),Qt::KeepAspectRatio));
            fit.moveCenter(target.center());
            p->drawPixmap(fit,*photo);
            p->restore();
        } else {
            using S = EditorStyle::Symbol;
            const auto glyph = kind == Audio ? S::Audio : kind == Image ? S::Image : kind == Video ? S::Video : S::Media;
            EditorStyle::icon(glyph).paint(p,QRect(target.center().x()-9,target.center().y()-9,18,18));
        }
        auto text = row.adjusted(width+15,6,-6,-6);
        p->setPen(QColor("#F1F3F7"));
        const auto name = idx.data().toString();
        p->drawText(text,Qt::AlignLeft|Qt::AlignTop,option.fontMetrics.elidedText(name,Qt::ElideMiddle,text.width()));
        const auto count = idx.data(UsageRole).toInt();
        auto metadataFont = option.font;
        metadataFont.setPixelSize(11);
        p->setFont(metadataFont);
        p->setPen(QColor(selected ? "#9AEFD8" : "#A4AAB6"));
        auto format = QFileInfo(name).suffix().toUpper();
        if (format.isEmpty()) format = "Media";
        const QString meta = format + (count ? QString("  ·  Used %1×").arg(count) : QString("  ·  Unused"));
        p->drawText(text,Qt::AlignLeft|Qt::AlignBottom,p->fontMetrics().elidedText(meta,Qt::ElideRight,text.width()));
        p->restore();
    }

private:
    void next()
    {
        while (!waiting.isEmpty()) {
            active = waiting.takeFirst();
            if (!active.isValid() || view->isRowHidden(active.row())
                || !view->visualRect(active).intersects(view->viewport()->rect()))
                continue;
            const auto path = active.data(Qt::UserRole).toString();
            if (cache.contains(path)) continue;
            decoding = true;
            version = generation;
            job.setFuture(QtConcurrent::run([path] {
                const auto resolved = resolveCazyAsset(path,cazyStorageConfig());
                const auto stamp = PreviewFileStamp::read(QFileInfo(resolved));
                return Thumbnail{thumbnail(resolved), stamp};
            }));
            return;
        }
        active = QPersistentModelIndex{};
    }

    QListWidget* view;
    QFutureWatcher<Thumbnail> job;
    mutable QTimer pending;
    mutable QList<QPersistentModelIndex> waiting;
    QPersistentModelIndex active;
    QCache<QString,Cached> cache{96};
    quint64 generation = 0, version = 0;
    bool decoding = false;
};
}

ProjectMedia::ProjectMedia(QBoxLayout* layout)
{
    auto* filters = new QHBoxLayout;
    search = new QLineEdit;
    search->setObjectName("mediaSearch");
    search->setClearButtonEnabled(true);
    search->setPlaceholderText("Search media");
    search->setAccessibleName("Find project media by name or path");
    type = new QComboBox;
    type->setObjectName("mediaType");
    type->setAccessibleName("Filter project media");
    type->addItems({"All","Video","Images","Audio","Unused","Other"});
    filters->addWidget(search,1);
    filters->addWidget(type);
    layout->addLayout(filters);
    setObjectName("projectMedia");
    setAccessibleName("Project media");
    setItemDelegate(new MediaRows(this));
    setVerticalScrollMode(QAbstractItemView::ScrollPerPixel);
    setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    setUniformItemSizes(true);
    setMouseTracking(true);
    connect(search,&QLineEdit::textChanged,this,&ProjectMedia::filter);
    connect(type,&QComboBox::currentIndexChanged,this,&ProjectMedia::filter);
}

void ProjectMedia::clearFilters()
{
    if (type->currentIndex() == All && search->text().isEmpty()) return;
    const QSignalBlocker blockSearch(search), blockType(type);
    type->setCurrentIndex(All);
    search->clear();
    filter();
}

void ProjectMedia::invalidateThumbnails()
{
    static_cast<MediaRows*>(itemDelegate())->reset();
}

void ProjectMedia::validateThumbnail(const QString& path, const PreviewFileStamp& media)
{
    static_cast<MediaRows*>(itemDelegate())->validate(path, media);
}

void ProjectMedia::sync(const EditProject& project, bool reset)
{
    const QSignalBlocker blocked(this);
    const bool rebuild = reset || files != project.media;
    if (reset) {
        clearFilters();
        invalidateThumbnails();
    }
    if (rebuild) {
        const auto existing = currentItem() ? currentItem()->data(Qt::UserRole).toString() : QString{};
        clear();
        files = project.media;
        for (const auto& path : std::as_const(files)) {
            auto* row = new QListWidgetItem(QFileInfo(path).fileName(),this);
            row->setData(Qt::UserRole,path);
            row->setData(KindRole,mediaKind(path));
            row->setToolTip(path);
        }
        if (!reset && !existing.isEmpty()) setCurrentRow(files.indexOf(existing));
    }
    QHash<QString,int> counts;
    for (const auto& part : project.clips)
        if (!part.path.isEmpty()) ++counts[part.path];
    if (!rebuild && usage == counts) return;
    usage = std::move(counts);
    for (int i=0; i<count(); ++i)
        item(i)->setData(UsageRole,usage.value(files.at(i)));
    filter();
}

void ProjectMedia::filter()
{
    const auto query = search->text().trimmed();
    const auto target = type->currentIndex();
    matches = 0;
    for (int i=0; i<count(); ++i) {
        const bool show = (target == All || (target == Unused ? !usage.contains(files.at(i))
            : target == item(i)->data(KindRole).toInt()))
            && (query.isEmpty() || files.at(i).contains(query, Qt::CaseInsensitive));
        if (isRowHidden(i) == show) setRowHidden(i,!show);
        if (show) ++matches;
    }
    if (currentItem() && currentItem()->isHidden()) setCurrentRow(-1);
    viewport()->update();
}

void ProjectMedia::paintEvent(QPaintEvent* event)
{
    QListWidget::paintEvent(event);
    if (matches) return;
    QPainter paint(viewport());
    auto bounds = viewport()->rect().adjusted(6,6,-6,-6);
    if (bounds.height() >= 82) {
        const QRect glyph(bounds.center().x()-14,bounds.center().y()-32,28,28);
        EditorStyle::icon(count() ? EditorStyle::Symbol::Search : EditorStyle::Symbol::Media).paint(&paint,glyph);
        bounds.setTop(bounds.center().y()+6);
    }
    paint.setPen(QColor("#A4AAB6"));
    paint.drawText(bounds, Qt::AlignHCenter|Qt::AlignTop|Qt::TextWordWrap,
                   count() ? "No matching files" : "Drop media here or choose Import");
}

int browseImports(QWidget* parent, const QStringList& paths, int selected)
{
    if (paths.isEmpty()) return -1;
    QDialog dialog(parent);
    dialog.setWindowTitle("Project Media - Large view");
    auto* layout = new QVBoxLayout(&dialog);
    auto* splitter = new QSplitter(&dialog);
    layout->addWidget(splitter, 1);
    auto* list = new QListWidget(splitter);
    list->setIconSize({212, 120});
    list->setViewMode(QListView::IconMode);
    list->setMovement(QListView::Static);
    list->setResizeMode(QListView::Adjust);
    list->setGridSize({232, 154});
    list->setTextElideMode(Qt::ElideMiddle);
    auto* monitor = new PreviewMonitor(splitter);
    splitter->setSizes({260, 900});
    splitter->setStretchFactor(1, 1);
    auto* name = new ImportName(&dialog);
    layout->addWidget(name);
    auto* controls = new QHBoxLayout;
    layout->addLayout(controls);
    auto* play = new QPushButton("Play", &dialog);
    auto* seek = new QSlider(Qt::Horizontal, &dialog);
    seek->setRange(0, 10000);
    auto* close = new QPushButton("Close", &dialog);
    controls->addWidget(play);
    controls->addWidget(seek, 1);
    controls->addWidget(close);
    auto* player = monitor->transport();
    QObject::connect(close, &QPushButton::clicked, &dialog, &QDialog::accept);
    QObject::connect(play, &QPushButton::clicked, &dialog, [player] {
        if (player->playbackState() == QMediaPlayer::PlayingState) player->pause();
        else player->play();
    });
    QObject::connect(player, &QMediaPlayer::playbackStateChanged, play, [play](auto state) {
        play->setText(state == QMediaPlayer::PlayingState ? "Pause" : "Play");
    });
    QObject::connect(player, &QMediaPlayer::positionChanged, seek, [seek, player](qint64 ms) {
        if (!seek->isSliderDown() && player->duration()>0) seek->setValue(int(ms*10000/player->duration()));
    });
    QObject::connect(seek, &QSlider::actionTriggered, player, [seek, player] {
        if (player->isSeekable()) player->setPosition(player->duration()*seek->sliderPosition()/10000);
    });
    const auto storage = cazyStorageConfig();
    QStringList resolved;
    const auto icon = list->style()->standardIcon(QStyle::SP_FileIcon);
    for (const auto& path : paths) {
        resolved.append(resolveCazyAsset(path, storage));
        auto* item = new QListWidgetItem(icon, QFileInfo(path).fileName(), list);
        item->setToolTip(path);
    }
    QObject::connect(list, &QListWidget::currentRowChanged, &dialog, [&](int row) {
        if (row < 0) return;
        const auto& path = resolved.at(row);
        monitor->clear();
        name->setCaption(QFileInfo(paths.at(row)).fileName());
        QImageReader reader(path);
        const bool still = reader.canRead();
        const bool available = QFileInfo(path).isFile();
        play->setEnabled(available && !still);
        seek->setEnabled(available && !still);
        seek->setValue(0);
        if (!available) { name->setCaption("File unavailable: " + path); return; }
        if (still) {
            reader.setAutoTransform(true);
            const auto size = reader.size();
            if (qMax(size.width(), size.height()) > 3840)
                reader.setScaledSize(size.scaled(3840,3840,Qt::KeepAspectRatio));
            auto frame = reader.read();
            if (frame.isNull()) name->setCaption(reader.errorString());
            else monitor->showStill(std::move(frame));
        } else monitor->load(path, 0, 1, 1, ClipLook::Normal, false);
    });
    list->setCurrentRow(qBound(0, selected, int(paths.size())-1));
    // Decode one thumbnail at a time. An in-flight task owns its path if the window closes.
    QFutureWatcher<QImage> watcher;
    int next = 0;
    QObject::connect(&watcher, &QFutureWatcher<QImage>::finished, &dialog, [&] {
        const auto frame = watcher.result();
        if (!frame.isNull()) list->item(next)->setIcon(QPixmap::fromImage(frame));
        if (++next < resolved.size())
            watcher.setFuture(QtConcurrent::run(thumbnail, resolved.at(next)));
    });
    watcher.setFuture(QtConcurrent::run(thumbnail, resolved.front()));
    dialog.setWindowState(Qt::WindowMaximized);
    dialog.exec();
    return list->currentRow();
}
