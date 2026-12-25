#include "command_picker.h"
#include "editor_style.h"
#include "editor_viewport.h"

#include <QAction>
#include <QDialog>
#include <QKeyEvent>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QMenu>
#include <QMenuBar>
#include <QPainter>
#include <QPointer>
#include <QRegularExpression>
#include <QStyledItemDelegate>
#include <QVBoxLayout>
#include <algorithm>
#include <utility>

namespace {
enum { EntryRole = Qt::UserRole, GroupRole, ShortcutRole, StateRole };

QString words(QString text)
{
    static const QRegularExpression separators(R"([^\p{L}\p{N}]+)");
    return text.toCaseFolded().replace(separators, " ").simplified();
}

struct Command {
    QPointer<QAction> action;
    QString label, group, keys, search, name;
};

void collect(QList<Command>& items, const QList<QAction*>& actions, const QString& group,
             const QHash<QAction*, QString>& keys)
{
    for (auto* a : actions) {
        if (!a || !a->isVisible() || a->isSeparator() || a->objectName() == "showEditorCommands") continue;
        const auto label = a->text().section('\t',0,0).remove('&').trimmed();
        if (label.isEmpty()) continue;
        if (auto* child = a->menu()) {
            collect(items, child->actions(), group.isEmpty() ? label : group + " / " + label, keys);
            continue;
        }
        const auto aliases = a->property("searchTerms").toString();
        const auto key = keys.value(a, a->shortcut().toString(QKeySequence::NativeText));
        items.append(Command{a, label, group, key, words(label + " " + group + " " + aliases + " " + key), words(label)});
    }
}

class ResultDelegate final : public QStyledItemDelegate {
public:
    using QStyledItemDelegate::QStyledItemDelegate;
    QSize sizeHint(const QStyleOptionViewItem& option, const QModelIndex&) const override {
        return {140, qMax(42, option.fontMetrics.height()*2 + 12)};
    }
    void paint(QPainter* p, const QStyleOptionViewItem& option, const QModelIndex& idx) const override
    {
        p->save();
        const bool on = option.state.testFlag(QStyle::State_Enabled);
        const bool active = option.state.testFlag(QStyle::State_Selected);
        const auto box = option.rect.adjusted(1,1,-1,-1);
        if (active || option.state.testFlag(QStyle::State_MouseOver)) {
            p->setRenderHint(QPainter::Antialiasing);
            p->setBrush(QColor(active ? "#1D413B" : "#242B34"));
            p->setPen(Qt::NoPen);
            p->drawRoundedRect(box,5,5);
        }
        auto textRect = box.adjusted(12,4,-12,-4);
        const auto keys = idx.data(ShortcutRole).toString();
        if (!keys.isEmpty()) {
            p->setPen(QColor(active ? "#9FEFDA" : "#A4AAB6"));
            const auto keyWidth = qMin(option.fontMetrics.horizontalAdvance(keys)+8, textRect.width()/3);
            p->drawText(textRect,Qt::AlignVCenter|Qt::AlignRight,option.fontMetrics.elidedText(keys,Qt::ElideRight,keyWidth));
            textRect.adjust(0,0,-keyWidth-12,0);
        }
        p->setPen(QColor(on ? "#F1F3F7" : "#8F98A7"));
        const auto name = idx.data().toString();
        p->drawText(textRect, Qt::AlignTop|Qt::AlignLeft, option.fontMetrics.elidedText(name,Qt::ElideRight,textRect.width()));
        auto small = option.font;
        small.setPixelSize(11);
        p->setFont(small);
        p->setPen(QColor(active ? "#91EACF" : "#A4AAB6"));
        const auto category = idx.data(GroupRole).toString() + idx.data(StateRole).toString();
        p->drawText(textRect, Qt::AlignBottom|Qt::AlignLeft, p->fontMetrics().elidedText(category,Qt::ElideMiddle,textRect.width()));
        p->restore();
    }
};

class CommandDialog final : public QDialog {
public:
    CommandDialog(QWidget* parent, QMenuBar* menus, const QHash<QAction*,QString>& bindings)
        : QDialog(parent)
    {
        setWindowTitle("Find a command");
        setObjectName("editorCommands");
        EditorViewport::fit(this,{610,490});
        collect(entries,menus->actions(),{},bindings);
        auto* layout = new QVBoxLayout(this);
        layout->setContentsMargins(14,14,14,12);
        input = new QLineEdit;
        input->setObjectName("commandSearch");
        input->setAccessibleName("Filter editor commands");
        input->setPlaceholderText("Find a tool, setting or keyboard shortcut");
        input->addAction(EditorStyle::icon(EditorStyle::Symbol::Search),QLineEdit::LeadingPosition);
        input->setClearButtonEnabled(true);
        input->installEventFilter(this);
        results = new QListWidget;
        results->setObjectName("commands");
        results->setAccessibleName("Available commands");
        results->setItemDelegate(new ResultDelegate(results));
        results->setUniformItemSizes(true);
        results->setMouseTracking(true);
        results->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
        results->setVerticalScrollMode(QAbstractItemView::ScrollPerPixel);
        feedback = new QLabel;
        feedback->setWordWrap(true);
        feedback->setProperty("role","muted");
        layout->addWidget(input);
        layout->addWidget(results,1);
        layout->addWidget(feedback);
        connect(input,&QLineEdit::textChanged,this,&CommandDialog::filter);
        connect(input,&QLineEdit::returnPressed,this,[this] { choose(results->currentItem()); });
        connect(results,&QListWidget::itemActivated,this,&CommandDialog::choose);
        connect(results,&QListWidget::itemClicked,this,&CommandDialog::choose);
        filter({});
        input->setFocus();
    }
    QPointer<QAction> selected;
protected:
    bool eventFilter(QObject* target, QEvent* event) override
    {
        if (target == input && event->type() == QEvent::KeyPress) {
            const int key = static_cast<QKeyEvent*>(event)->key();
            if (key == Qt::Key_Down || key == Qt::Key_Up) {
                const int delta = key == Qt::Key_Down ? 1 : -1;
                for (int i = results->currentRow()+delta; i >= 0 && i < results->count(); i += delta) {
                    if (!results->item(i)->flags().testFlag(Qt::ItemIsEnabled)) continue;
                    results->setCurrentRow(i);
                    break;
                }
                return true;
            }
        }
        return QDialog::eventFilter(target,event);
    }
private:
    void choose(QListWidgetItem* row)
    {
        if (!row || !row->flags().testFlag(Qt::ItemIsEnabled)) return;
        const auto& command = entries.at(row->data(EntryRole).toInt());
        if (!command.action || !command.action->isEnabled() || !command.action->isVisible()) return;
        selected = command.action;
        accept();
    }
    void filter(const QString& text)
    {
        const auto query = words(text);
        const auto terms = query.split(' ',Qt::SkipEmptyParts);
        struct Match { int index, score; };
        QList<Match> hits;
        for (int i=0;i<entries.size();++i) {
            const auto& item = entries.at(i);
            if (!item.action || !item.action->isVisible()) continue;
            if (!std::all_of(terms.cbegin(),terms.cend(),[&](const auto& word){return item.search.contains(word);})) continue;
            int score = 0;
            if (!query.isEmpty()) {
                score = item.name == query ? 200 : item.name.startsWith(query) ? 140 : item.name.contains(query) ? 110 : 50;
                for (const auto& word : terms) if (item.name.contains(word)) score += 10;
                if (words(item.keys)==query) score += 150;
            } else {
                score = item.action->property("quickRank").toInt();
            }
            hits.append(Match{i,score});
        }
        std::stable_sort(hits.begin(),hits.end(),[](const auto& a,const auto& b){ return a.score>b.score; });
        results->setUpdatesEnabled(false);
        results->clear();
        int current = -1;
        const bool unavailableMatch = !query.isEmpty() && !hits.isEmpty()
            && !entries.at(hits.first().index).action->isEnabled();
        for (const auto& hit : std::as_const(hits)) {
            const auto& item = entries.at(hit.index);
            const auto* action = item.action.data();
            auto* row = new QListWidgetItem(item.label,results);
            row->setData(EntryRole,hit.index);
            row->setData(GroupRole,item.group);
            row->setData(ShortcutRole,item.keys);
            QString state;
            if (!action->isEnabled()) {
                row->setFlags(Qt::NoItemFlags);
                state = "   ·   Unavailable";
            } else {
                if (action->isCheckable()) state = action->isChecked() ? "   ·   On" : "   ·   Off";
                if (current < 0 && !unavailableMatch) current = results->count()-1;
            }
            row->setData(StateRole,state);
            row->setData(Qt::AccessibleTextRole,item.label + "   " + item.group + state + "   " + item.keys);
        }
        results->setCurrentRow(current);
        results->scrollToTop();
        results->setUpdatesEnabled(true);
        feedback->setText(hits.isEmpty() ? "No matches. Try “speed”, “scope” or “export”."
            : current < 0 ? "The top match is unavailable. Choose another command or change your selection."
            : "↑ ↓   Select       Enter   Run command       Esc   Close");
    }
    QList<Command> entries;
    QLineEdit* input{};
    QListWidget* results{};
    QLabel* feedback{};
};
}

QAction* chooseEditorCommand(QWidget* parent,QMenuBar* menus,const QHash<QAction*, QString>& bindings)
{
    CommandDialog dialog(parent,menus,bindings);
    return dialog.exec() == QDialog::Accepted ? dialog.selected.data() : nullptr;
}
