#include "editor_style.h"

#include <QApplication>
#include <QFrame>
#include <QIconEngine>
#include <QLabel>
#include <QMouseEvent>
#include <QPaintEvent>
#include <QPainter>
#include <QPainterPath>
#include <QPushButton>
#include <QStyleHints>
#include <QTabBar>
#include <QToolButton>
#include <array>
#include <utility>

namespace EditorStyle {
namespace {
constexpr auto ink = "#F1F3F7";
constexpr auto secondary = "#A4AAB6";
constexpr auto accent = "#57E3BF";
constexpr auto contrast = "#092C25";

// A single 24-unit grid keeps the buttons and the library rail crisp at
// fractional Windows display scales, with no platform-dependent symbol font.
void stroke(QPainter& p, Symbol symbol, QColor color)
{
    p.setRenderHint(QPainter::Antialiasing);
    p.setPen(QPen(color, 1.75, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
    p.setBrush(Qt::NoBrush);
    const auto line = [&p](qreal x, qreal y, qreal u, qreal v) { p.drawLine(QLineF(x, y, u, v)); };
    const auto box = [&p](qreal x, qreal y, qreal w, qreal h, qreal r=2.) { p.drawRoundedRect(QRectF(x,y,w,h),r,r); };
    const auto dot = [&p](qreal x, qreal y, qreal r) { p.drawEllipse(QPointF(x, y), r, r); };
    const auto path = [&p](std::initializer_list<QPointF> vertices) {
        p.drawPolyline(vertices.begin(), int(vertices.size()));
    };
    using enum Symbol;
    switch (symbol) {
    case Brand:
        p.setPen(Qt::NoPen); p.setBrush(color);
        p.drawPolygon(QPolygonF{{2,12},{7,3},{16,3},{13,8},{10,8},{8,12},{10,16},{13,16},{16,21},{7,21}});
        p.drawPolygon(QPolygonF{{13,7},{22,12},{13,17}});
        break;
    case Media:
        box(3,6,15,14); path({{7,3},{19,3},{21,5},{21,16}});
        path({{4,17},{8,13},{11,16},{14,12},{17,16}}); dot(8,10,1); break;
    case Effects: case Magic:
        path({{4,16},{12,8},{16,12},{8,20},{4,20},{4,16}});
        line(9,11,13,15); line(17,3,17,8); line(14.5,5.5,19.5,5.5);
        line(19,15,19,19); line(17,17,21,17); line(5,5,5,9); line(3,7,7,7); break;
    case Transition:
        box(2.5,5,19,14); path({{4,6},{12,12},{4,18}}); path({{20,6},{12,12},{20,18}}); break;
    case Text: path({{5,7},{5,4},{19,4},{19,7}}); line(12,4,12,20); line(8,20,16,20); break;
    case Generate: box(3,3,8,8,1.5); dot(17,7,4); path({{7,13},{11,21},{3,21},{7,13}}); box(14,14,6,6); break;
    case Preset: case Settings:
        for (int i=0; i<3; ++i) {
            const double y=5+i*7, x=i==1?8:16;
            line(3,y,x-2.25,y); line(x+2.25,y,21,y); dot(x,y,2.25);
        }
        break;
    case Audio: case Volume:
        for(int i=0;i<5;++i) {
            const qreal h = std::array<qreal,5>{3,8,5,9,2.5}[i];
            line(4+i*4,12-h,4+i*4,12+h);
        }
        break;
    case Templates: box(3,4,18,16); line(11,4,11,20); line(11,12,21,12); break;
    case Open: case Folder: path({{3,10},{3,6},{5,4},{10,4},{12,7},{19,7},{20,10}});
        path({{3,10},{22,10},{19,19},{17,20},{5,20},{3,18},{3,10}}); break;
    case Import: case Export: {
        const bool out = symbol == Export; const qreal y=out?3:14;
        path({{4,13},{4,19},{6,21},{18,21},{20,19},{20,13}});
        line(12,3,12,14); path({{7,y+(out?5:-5)},{12,y},{17,y+(out?5:-5)}}); break;
    }
    case Save:
        path({{4,3},{16,3},{21,8},{21,20},{3,20},{3,3},{4,3}});
        path({{7,3},{7,9},{15,9},{15,3}}); path({{7,20},{7,14},{17,14},{17,20}}); break;
    case Undo: case Redo: {
        p.save();
        if(symbol == Redo) { p.translate(24,0); p.scale(-1,1); }
        QPainterPath curve; curve.moveTo(4,8); curve.lineTo(14,8); curve.cubicTo(22,8,22,19,14,19);
        curve.lineTo(11,19); p.drawPath(curve); path({{8,4},{4,8},{8,12}}); p.restore(); break;
    }
    case Search: dot(10.5,10.5,6.75); line(16,16,21,21); break;
    case Star:
        path({{12,2.5},{15,8.5},{21.5,9.5},{16.75,14.25},{18,21},{12,18},{6,21},{7.25,14.25},
              {2.5,9.5},{9,8.5},{12,2.5}}); break;
    case Grid: for(int x:{4,14})for(int y:{4,14})box(x,y,6,6,1); break;
    case Add: line(4,12,20,12);line(12,4,12,20);break;
    case Remove: line(3,6,21,6);line(9,3,15,3);path({{5,6},{7,21},{17,21},{19,6}});
        line(10,10,10.5,17);line(14,10,13.5,17);break;
    case Previous: case Next:
        p.save(); if (symbol==Previous){p.translate(24,0);p.scale(-1,1);}
        p.setBrush(color); p.drawPolygon(QPolygonF{{6,6},{15,12},{6,18}});line(18,5,18,19);p.restore();break;
    case Play: p.setBrush(color);p.drawPolygon(QPolygonF{{6,4},{20,12},{6,20}});break;
    case Pause: p.setBrush(color);box(6,4,3,16,1);box(15,4,3,16,1);break;
    case Stop: p.setBrush(color);box(5,5,14,14);break;
    case Transform: box(6,6,12,12,0);box(3,3,5,5,1);box(16,16,5,5,1);line(7,17,17,7);break;
    case Canvas: path({{6,3},{6,18},{21,18}});path({{3,6},{18,6},{18,21}});break;
    case Tracks: box(3,4,11,6,1);box(7,14,14,6,1);line(18,7,22,7);line(20,5,20,9);break;
    case Split: dot(6.5,6.5,3.25);dot(6.5,17.5,3.25);line(9,9,21,19);line(9,15,21,5);break;
    case Duplicate: box(3,3,13,13);path({{20,8},{21,9},{21,20},{20,21},{9,21},{8,20}});break;
    case Ripple: line(12,4,12,20);line(2,12,8,12);path({{5,9},{8,12},{5,15}});
        line(16,12,22,12);path({{19,9},{16,12},{19,15}});break;
    case Snap: {
        QPainterPath u;u.moveTo(4,4);u.lineTo(4,13);u.cubicTo(4,24,20,24,20,13);
        u.lineTo(20,4);u.lineTo(15,4);u.lineTo(15,13);u.cubicTo(15,17,9,17,9,13);u.lineTo(9,4);u.closeSubpath();
        p.drawPath(u);line(4,8,9,8);line(15,8,20,8);break;
    }
    case Fit: case Focus:
        path({{4,9},{4,4},{9,4}});path({{15,4},{20,4},{20,9}});
        path({{4,15},{4,20},{9,20}});path({{15,20},{20,20},{20,15}});
        if(symbol==Focus)dot(12,12,3);break;
    case Color: dot(12,8,5);dot(8,15,5);dot(16,15,5);break;
    case Clock: dot(12,12,9);path({{12,6},{12,12},{16,14}});break;
    case More: p.setBrush(color); for (int x:{5,12,19})dot(x,12,.9);break;
    case Close: line(6,6,18,18);line(6,18,18,6);break;
    case Cut: box(2,6,8,12);box(14,6,8,12);break;
    case Video: box(3,5,18,14);p.setBrush(color);p.drawPolygon(QPolygonF{{10,9},{15,12},{10,15}});break;
    case Image: box(3,4,18,16);dot(9,9,1.6);path({{4,18},{9,13},{12,16},{16,11},{21,16}});break;
    case Check: path({{4,12},{10,18},{21,6}});break;
    case Chevron: path({{6,9},{12,15},{18,9}});break;
    case Keyboard: box(2,5,20,14);line(7,15,17,15);for(int x:{6,10,14,18})line(x,9,x,10);break;
    case Marker: path({{6,3},{18,3},{18,13},{12,20},{6,13},{6,3}});break;
    }
}

class SymbolEngine final : public QIconEngine {
public:
    SymbolEngine(Symbol id, bool bright) : symbol(id), filled(bright) {}
    QIconEngine* clone() const override { return new SymbolEngine(symbol, filled); }
    QPixmap pixmap(const QSize& size, QIcon::Mode mode, QIcon::State state) override {
        QPixmap result(size);
        result.fill(Qt::transparent);
        QPainter painter(&result);
        paint(&painter, QRect(QPoint(),size), mode, state);
        return result;
    }
    void paint(QPainter* painter, const QRect& area, QIcon::Mode mode, QIcon::State state) override {
        painter->save();
        const auto side = qMin(area.width(), area.height());
        painter->translate(area.x() + (area.width()-side)/2., area.y() + (area.height()-side)/2.);
        painter->scale(side/24., side/24.);
        stroke(*painter, symbol, QColor(mode == QIcon::Disabled ? "#737C8E"
            : filled ? contrast : state == QIcon::On ? accent : ink));
        painter->restore();
    }
private:
    Symbol symbol;
    bool filled;
};

class Brand final : public QWidget {
public:
    explicit Brand(QWidget* parent) : QWidget(parent) { setAccessibleName("CAZY AI"); setFixedSize(79,40); }
    QSize sizeHint() const override { return {79,40}; }
    QSize minimumSizeHint() const override { return sizeHint(); }
protected:
    void paintEvent(QPaintEvent*) override {
        QPainter p(this);
        p.translate(10,7); p.save(); p.scale(1.08,1.08);
        stroke(p,Symbol::Brand,QColor(accent)); p.restore();
        auto f=font();f.setPixelSize(16);f.setWeight(QFont::Bold);f.setLetterSpacing(QFont::AbsoluteSpacing,.6);
        p.setFont(f);p.setPen(QColor(ink));p.drawText(QRect(32,0,36,26),Qt::AlignVCenter|Qt::AlignLeft,"CAI");
    }
};

class Caption final : public QLabel {
public:
    Caption(const QString& value, QWidget* parent) : QLabel(value,parent) {
        setTextFormat(Qt::PlainText);
        setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Preferred);
    }
protected:
    void paintEvent(QPaintEvent*) override {
        QPainter p(this);
        p.setPen(palette().color(QPalette::WindowText));
        p.drawText(contentsRect(), Qt::AlignLeft|Qt::AlignVCenter, fontMetrics().elidedText(text(),Qt::ElideMiddle,contentsRect().width()));
    }
    bool event(QEvent* e) override {
        if (e->type() == QEvent::ToolTip) setToolTip(text().toHtmlEscaped());
        return QLabel::event(e);
    }
};

class WidthWatcher final : public QObject {
public:
    WidthWatcher(QWidget* widget, std::function<void(int)> handler) : QObject(widget),changed(std::move(handler)) {
        widget->installEventFilter(this);
    }
protected:
    bool eventFilter(QObject* target, QEvent* event) override {
        if (event->type() == QEvent::Resize || event->type() == QEvent::Show)
            changed(static_cast<QWidget*>(target)->width());
        return false;
    }
private:
    std::function<void(int)> changed;
};

class Rail final : public QTabBar {
public:
    explicit Rail(QWidget* parent) : QTabBar(parent) {
        setAccessibleName("Editing library");
        setMouseTracking(true);
        setExpanding(false);
        setDrawBase(false);
        setElideMode(Qt::ElideNone);
        setUsesScrollButtons(false);
    }
protected:
    // Let Qt shrink all tabs together. Querying the parent's height while
    // it is laying out the dock can cache the old size until a tab changes.
    QSize tabSizeHint(int) const override { return {64,55}; }
    QSize minimumTabSizeHint(int) const override { return {64,34}; }
    void mouseMoveEvent(QMouseEvent* event) override {
        const auto next = tabAt(event->pos());
        if (hover != next) { hover = next; update(); }
        QTabBar::mouseMoveEvent(event);
    }
    void leaveEvent(QEvent* event) override { hover = -1; update(); QTabBar::leaveEvent(event); }
    void paintEvent(QPaintEvent* event) override {
        QPainter p(this);
        p.setClipRegion(event->region());
        p.fillRect(rect(), QColor("#101216"));
        p.setRenderHint(QPainter::Antialiasing);
        auto label = font();
        label.setPixelSize(11);
        label.setWeight(QFont::DemiBold);
        p.setFont(label);
        for (int i = 0; i < count(); ++i) {
            const auto r = tabRect(i);
            if (!event->rect().intersects(r)) continue;
            const bool current = currentIndex() == i;
            const auto c = QColor(current ? accent : i == hover ? ink : secondary);
            if (current || i == hover) {
                p.setBrush(QColor(current ? "#17312D" : "#21252D"));
                p.setPen(current && hasFocus() ? QPen(QColor(accent)) : QPen(Qt::NoPen));
                const int border = r.height() < 41 ? 1 : 3;
                p.drawRoundedRect(r.adjusted(4,border,-4,-border), 7,7);
            }
            const auto id = Symbol(tabData(i).toInt());
            const auto h = r.height();
            const int top = qMax(0,(h-36)/2);
            const int size = h < 40 ? 16 : 20;
            p.save(); p.translate(r.center().x()+1-size/2,r.y()+top); p.scale(size/24.,size/24.); stroke(p,id,c); p.restore();
            p.setPen(c);
            p.drawText(QRect(r.x(),r.y()+top+size,r.width(),16),Qt::AlignCenter,tabToolTip(i).section(" · ",0,0));
        }
    }
private:
    int hover = -1;
};

class Resources final : public QTabWidget {
public:
    explicit Resources(QWidget* parent) : QTabWidget(parent) {
        setObjectName("resourceBrowser");
        setTabBar(new Rail(this));
        setTabPosition(QTabWidget::West);
        setUsesScrollButtons(false);
    }
protected:
    void tabInserted(int i) override {
        QTabWidget::tabInserted(i);
        using enum Symbol;
        struct Section { const char* name; Symbol id; };
        static constexpr Section list[] = {{"Media", Media}, {"Effects", Effects}, {"Transitions", Transition},
            {"Text", Text}, {"Create", Generate}, {"Presets", Preset}, {"Audio", Audio}, {"Templates", Templates}};
        if (i >= 0 && i < int(std::size(list))) {
            tabBar()->setTabData(i, int(list[i].id));
            setTabToolTip(i, QString::fromUtf8(list[i].name) + " · " + tabText(i));
            tabBar()->setAccessibleTabName(i, tabText(i));
        }
    }
};
}

QIcon icon(Symbol symbol, bool primary) { return QIcon(new SymbolEngine(symbol, primary)); }
void decorate(QPushButton* button, Symbol id, const QString& help, bool compact)
{
    button->setToolTip(help);
    button->setAccessibleName(help);
    button->setIcon(icon(id, button->property("primary").toBool()));
    button->setIconSize({17,17});
    button->setProperty("iconOnly", compact);
    if (compact) {
        button->setText({});
        button->setFixedSize(31,30);
    }
}
QToolButton* tool(QWidget* parent, Symbol id, const QString& help)
{
    auto* button = new QToolButton(parent);
    button->setIcon(icon(id));
    button->setIconSize({18,18});
    button->setAccessibleName(help);
    button->setToolTip(help);
    button->setFixedSize(30,30);
    return button;
}
QWidget* divider(QWidget* parent)
{
    auto* line = new QFrame(parent);
    line->setObjectName("toolDivider");
    line->setFixedSize(1,18);
    return line;
}
QWidget* brand(QWidget* parent) { return new Brand(parent); }
QLabel* caption(const QString& title,QWidget* parent) { return new Caption(title,parent); }
void watchWidth(QWidget* widget,std::function<void(int)> changed) { new WidthWatcher(widget,std::move(changed)); }
QTabWidget* resourceBrowser(QWidget* parent) { return new Resources(parent); }
}

void EditorStyle::apply(QApplication& app)
{
    app.styleHints()->setColorScheme(Qt::ColorScheme::Dark);
    app.setStyle("Fusion");
    auto type = app.font();
    type.setFamilies({"Segoe UI Variable Text", "Segoe UI", type.family()});
    type.setPixelSize(qMax(13, type.pixelSize()));
    app.setFont(type);
    QPalette colors;
    colors.setColor(QPalette::Window, QColor("#16191F"));
    colors.setColor(QPalette::WindowText, QColor(ink));
    colors.setColor(QPalette::Base, QColor("#101216"));
    colors.setColor(QPalette::AlternateBase, QColor("#1B1F26"));
    colors.setColor(QPalette::Text, QColor(ink));
    colors.setColor(QPalette::Button, QColor("#232832"));
    colors.setColor(QPalette::ButtonText, QColor(ink));
    colors.setColor(QPalette::PlaceholderText, QColor("#929AA9"));
    colors.setColor(QPalette::Highlight, QColor("#205248"));
    colors.setColor(QPalette::HighlightedText, Qt::white);
    colors.setColor(QPalette::ToolTipBase, QColor("#252B34"));
    colors.setColor(QPalette::ToolTipText, QColor(ink));
    colors.setColor(QPalette::Link, QColor(accent));
    colors.setColor(QPalette::LinkVisited, QColor("#ADA6F5"));
    for (const auto role : {QPalette::WindowText, QPalette::Text, QPalette::ButtonText})
        colors.setColor(QPalette::Disabled, role, QColor("#838C9D"));
    app.setPalette(colors);
    app.setStyleSheet(R"(
        QMainWindow { background:#0B0D10; }
        QDockWidget { color:#CDD2DC; }
        QDockWidget::title { background:#16191F; padding:7px 9px; border-bottom:1px solid #292E37; }
        QDockWidget::close-button, QDockWidget::float-button { padding:2px; border:none; }
        QDockWidget::close-button:hover, QDockWidget::float-button:hover { background:#353A45; border-radius:3px; }
        QMenuBar { background:#121419; padding:3px 0; border-bottom:1px solid #2A2F39; }
        QMenuBar::item { padding:7px 8px; color:#D7DCE5; margin:1px; border-radius:5px; }
        QMenuBar::item:selected, QMenuBar::item:pressed { background:#292E37; color:#FFF; }
        QMenu { background:#1D2129; color:#EEF0F5; border:1px solid #3D444F; padding:5px; }
        QMenu::item { padding:6px 28px; border-radius:4px; }
        QMenu::separator { height:1px; background:#343B46; margin:5px 8px; }
        QMenu::item:selected { background:#285149; color:#FFF; }
        QMenu::item:disabled { color:#858E9D; }
        QToolTip { background:#262C35; color:#F1F3F7; border:1px solid #4F5967; padding:5px; }
        QStatusBar { background:#121419; color:#B4BDCD; border-top:1px solid #292E37; }
        QStatusBar::item { border:none; }
        QLabel[role="section"] { color:#ECF0F6; font-weight:600; }
        QLabel[role="muted"] { color:#ABB3BF; }
        QLabel[role="accent"] { color:#71E5C7; font-weight:600; }
        QFrame#toolDivider { background:#393F49; margin:0; }
        QCheckBox, QRadioButton { spacing:7px; padding:2px 0; }
        QCheckBox::indicator, QListWidget::indicator {
            width:14px; height:14px; border:1px solid #657083; border-radius:4px; background:#13161C;
        }
        QCheckBox::indicator:hover, QCheckBox::indicator:focus, QListWidget::indicator:hover {
            border-color:#68EBCD;
        }
        QCheckBox::indicator:checked, QListWidget::indicator:checked {
            background:#187961; border-color:#6EE9C7; image:url(:/branding/check.xpm);
        }
        QCheckBox::indicator:disabled { background:#272C34; border-color:#464F5B; }
        QCheckBox::indicator:checked:disabled { background:#35554E; image:url(:/branding/check.xpm); }
        QPushButton, QSpinBox, QDoubleSpinBox, QComboBox {
            background:#232832; border:1px solid #363C48; border-radius:5px; padding:5px 9px;
        }
        QPushButton[iconOnly="true"] { padding:0; background:transparent; border-color:transparent; }
        QPushButton[flat="true"] { border-color:transparent; background:transparent; }
        QToolButton { background:transparent; border:1px solid transparent; padding:3px; border-radius:5px; }
        QComboBox, QSpinBox, QDoubleSpinBox { padding-right:22px; background:#111419; }
        QComboBox::drop-down { width:21px; border:none; }
        QComboBox::down-arrow, QSpinBox::down-arrow, QDoubleSpinBox::down-arrow {
            image:url(:/branding/down.xpm); width:9px; height:5px;
        }
        QSpinBox::up-arrow, QDoubleSpinBox::up-arrow {
            image:url(:/branding/up.xpm); width:9px; height:5px;
        }
        QSpinBox::up-button, QDoubleSpinBox::up-button, QSpinBox::down-button, QDoubleSpinBox::down-button {
            width:17px; border:none; background:transparent;
        }
        QPushButton:hover, QComboBox:hover, QToolButton:hover,
        QPushButton[iconOnly="true"]:hover, QPushButton[flat="true"]:hover {
            background:#303742; border-color:#495362;
        }
        QPushButton:pressed, QToolButton:pressed { background:#14191E; }
        QPushButton:checked, QToolButton:checked, QPushButton[iconOnly="true"]:checked, QPushButton[flat="true"]:checked {
            background:#1A3934; color:#79E9CC; border-color:#326C60;
        }
        QPushButton:disabled, QComboBox:disabled, QSpinBox:disabled, QDoubleSpinBox:disabled {
            background:#1A1E25; color:#808A9A; border-color:#292F38;
        }
        QPushButton[primary="true"] { background:#57E3BF; color:#092C25; border-color:#57E3BF; font-weight:600; }
        QPushButton[primary="true"]:hover { background:#83EED1; border-color:#83EED1; }
        QPushButton[primary="true"]:pressed { background:#41C6A4; border-color:#41C6A4; }
        QPushButton[primary="true"]:disabled { background:#253C39; color:#8FA8A3; border-color:#2C4742; }
        QPushButton#openCommands { background:#1C2028; color:#B9C1CE; border-color:#303640; text-align:left; }
        QPushButton#openCommands:hover { background:#282E38; color:#EEF2F8; border-color:#505C6C; }
        QPushButton#playMonitor { border-radius:7px; padding:4px 9px; }
        QAbstractItemView, QLineEdit, QPlainTextEdit, QTextEdit {
            background:#111419; border:1px solid #333A46; border-radius:5px;
            selection-background-color:#245B50; selection-color:#FFF;
        }
        QLineEdit { padding:5px 7px; }
        QPlainTextEdit, QTextEdit { padding:6px; }
        QLineEdit:focus, QPlainTextEdit:focus, QTextEdit:focus, QComboBox:focus, QToolButton:focus,
        QPushButton:focus, QSpinBox:focus, QDoubleSpinBox:focus, QAbstractItemView:focus { border-color:#62CEB4; }
        QPushButton[primary="true"]:focus { border-color:#D2FFF4; }
        QSpinBox QLineEdit, QDoubleSpinBox QLineEdit { background:transparent; border:none; padding:0; }
        QComboBox QAbstractItemView { background:#1D2129; border:1px solid #4A5360; }
        QListWidget::item { padding:7px 5px; border-radius:4px; }
        QListWidget::item:hover { background:#242B34; }
        QListWidget::item:selected { background:#21463F; color:#EBFFF8; }
        QListWidget#mediaItems { border:0; background:#16191F; }
        QListWidget#mediaItems::item { padding:7px 6px; margin:1px 0; }
        QListWidget#visualGrid { border:0; background:#16191F; }
        QListWidget#visualGrid::item { padding:0; margin:0; }
        QListWidget#commands { border:none; background:#16191F; }
        QListWidget#commands::item { padding:10px; margin:1px; border-radius:5px; }
        QTableView { gridline-color:#28303B; }
        QHeaderView::section { background:#20252D; color:#CBD4E1; padding:5px; border:0; border-right:1px solid #343B46; }
        QTabWidget::pane { background:#16191F; border:0; }
        QTabBar { background:#16191F; }
        QTabBar::tab {
            background:#16191F; color:#AAB2C0; border:0; border-bottom:2px solid transparent;
            padding:7px 9px; margin:0;
        }
        QTabBar::tab:hover { background:#20252D; color:#F1F3F7; }
        QTabBar::tab:selected { background:#1B2729; color:#76E9CA; border-bottom:2px solid #57E3BF; }
        QTabBar::tab:disabled { color:#747D8A; }
        QTabBar::scroller { width:42px; }
        QTabBar QToolButton { background:#1D2129; border:1px solid #383F49; }
        QTabBar QToolButton:hover { background:#333B46; }
        QSlider::groove:horizontal { height:4px; background:#333A46; border-radius:2px; }
        QSlider::sub-page:horizontal { background:#49CFAE; border-radius:2px; }
        QSlider::handle:horizontal { background:#BCEEDF; width:10px; margin:-3px 0; border-radius:5px; }
        QSlider::handle:horizontal:hover, QSlider::handle:horizontal:focus { background:#57E3BF; }
        QSlider::handle:horizontal:disabled, QSlider::sub-page:horizontal:disabled { background:#545E6F; }
        QProgressBar { border:1px solid #333C47; background:#101318; border-radius:4px; text-align:center; }
        QProgressBar::chunk { background:#216D5B; border-radius:3px; }
        QScrollBar { background:#14181D; }
        QScrollBar:horizontal { height:10px; }
        QScrollBar:vertical { width:10px; }
        QScrollBar::handle { background:#424C5A; border:2px solid #14181D; border-radius:4px; }
        QScrollBar::handle:horizontal { min-width:26px; }
        QScrollBar::handle:vertical { min-height:26px; }
        QScrollBar::handle:hover { background:#647183; }
        QScrollBar::handle:pressed { background:#50CDAF; }
        QScrollBar::handle:disabled { background:#252B34; }
        QScrollBar::add-line:horizontal, QScrollBar::sub-line:horizontal { width:0; }
        QScrollBar::add-line:vertical, QScrollBar::sub-line:vertical { height:0; }
        QScrollBar::add-page, QScrollBar::sub-page { background:none; }
        QAbstractScrollArea::corner { background:#16191F; }
        QSplitter::handle, QMainWindow::separator { background:#090B0E; }
        QSplitter::handle:horizontal, QMainWindow::separator:vertical { width:5px; }
        QSplitter::handle:vertical, QMainWindow::separator:horizontal { height:5px; }
        QSplitter::handle:hover, QMainWindow::separator:hover { background:#4DAB96; }
        QGroupBox { border:1px solid #313843; border-radius:6px; margin-top:10px; padding-top:9px; }
        QGroupBox::title { subcontrol-origin:margin; left:9px; padding:0 5px; color:#DDE3ED; }
    )");
}
