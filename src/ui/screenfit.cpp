#include "screenfit.h"

#include <algorithm>

#include <QBoxLayout>
#include <QDialog>
#include <QDialogButtonBox>
#include <QEvent>
#include <QFileDialog>
#include <QGuiApplication>
#include <QMessageBox>
#include <QScreen>
#include <QScrollBar>
#include <QStyle>
#include <QTimer>
#include <QVariant>

#include "adjustdialogs.h"

namespace screenfit {
namespace {
constexpr int kTitleBar = 36, kFrame = 4;

QSize smallest(const QLayout* l)
{
    QSize s = l->totalMinimumSize();
    if (l->hasHeightForWidth()) s.setHeight(std::max(s.height(), l->totalMinimumHeightForWidth(std::max(s.width(), l->geometry().width()))));
    return s;
}

// Une fenêtre principale plus grande que l'écran (à cheval sur plusieurs) : ses boîtes ont sa place
QRect beyond(const QWidget* window)
{
    const QWidget* parent = window && window->isWindow() && window->parentWidget() ? window->parentWidget()->window() : nullptr;
    if (!parent || !parent->screen()) return {};
    const QSize all = parent->screen()->geometry().size();
    return parent->width() > all.width() || parent->height() > all.height() ? parent->geometry() : QRect();
}

// La dernière rangée de la boîte, si c'est celle des boutons
QLayoutItem* takeButtons(QLayout* l)
{
    if (auto* box = qobject_cast<QBoxLayout*>(l)) {
        if (box->direction() != QBoxLayout::TopToBottom || box->count() < 2) return nullptr;
        QLayoutItem* last = box->itemAt(box->count() - 1);
        const auto isButtons = [](QLayoutItem* i) { return i && qobject_cast<QDialogButtonBox*>(i->widget()); };
        bool found = isButtons(last);
        for (int i = 0; !found && last->layout() && i < last->layout()->count(); ++i) found = isButtons(last->layout()->itemAt(i));
        return found ? box->takeAt(box->count() - 1) : nullptr;
    }
    for (int i = l->count() - 1; i >= 0; --i)
        if (auto* b = qobject_cast<QDialogButtonBox*>(l->itemAt(i)->widget()); b && b->orientation() == Qt::Horizontal) return l->takeAt(i);
    return nullptr;
}

void wrap(QDialog* dialog)
{
    // Les actions relisent les champs dans l'ordre de leur création, que le changement de parent bouleverse
    QVariantList order;
    for (QWidget* w : dialog->findChildren<QWidget*>()) order << QVariant::fromValue<QObject*>(w);
    dialog->setProperty("fieldOrder", order);
    QWidget* focus = dialog->focusWidget();

    QLayout* inside = dialog->layout();
    const QMargins margins = inside->contentsMargins();
    QLayoutItem* buttons = takeButtons(inside);
    auto* body = new QWidget;
    body->setLayout(inside); // reprend la disposition et ses champs
    inside->setContentsMargins(0, 0, 0, 0);
    auto* scroll = new Scroll(body, dialog);
    scroll->setObjectName(QStringLiteral("dialogScroll"));
    auto* outer = new QVBoxLayout(dialog);
    outer->setContentsMargins(margins);
    outer->addWidget(scroll, 1);
    if (buttons) {
        if (QLayout* row = buttons->layout())
            outer->addLayout(row);
        else {
            outer->addWidget(buttons->widget());
            delete buttons;
        }
    }
    scroll->show();
    if (focus) focus->setFocus();
}

// Une boîte ouverte à cheval sur le bord de l'écran y revient tout entière
void bringIn(QDialog* dialog)
{
    if (!dialog->parentWidget() || !beyond(dialog).isNull()) return;
    const QRect all = dialog->screen()->availableGeometry(), now = dialog->frameGeometry();
    const QPoint at(std::max(all.left(), std::min(now.left(), all.right() + 1 - now.width())), std::max(all.top(), std::min(now.top(), all.bottom() + 1 - now.height())));
    if (dialog->isVisible() && at != now.topLeft()) dialog->move(at);
}

class Guard final : public QObject {
public:
    using QObject::QObject;
    bool eventFilter(QObject* o, QEvent* e) override
    {
        if (e->type() == QEvent::Show && !e->spontaneous())
            if (auto* d = qobject_cast<QDialog*>(o); d && d->isWindow() && !d->windowState().testAnyFlags(Qt::WindowMaximized | Qt::WindowFullScreen)) {
                fit(d);
                QTimer::singleShot(0, d, [d] { bringIn(d); }); // le gestionnaire de fenêtres l'a placée
            }
        return false;
    }
};
} // namespace

QSize room(const QWidget* window)
{
    const QScreen* screen = window && window->isWindow() && window->parentWidget() ? window->parentWidget()->screen() : window ? window->screen() : QGuiApplication::primaryScreen();
    if (!screen) return QSize(QWIDGETSIZE_MAX, QWIDGETSIZE_MAX);
    return (screen->availableGeometry().size() - QSize(2 * kFrame, kTitleBar + kFrame)).expandedTo(beyond(window).size());
}

void fit(QDialog* dialog)
{
    if (!dialog->layout() || !dialog->parentWidget() || qobject_cast<QMessageBox*>(dialog) || qobject_cast<QFileDialog*>(dialog)) return;
    const QSize most = room(dialog);
    if (dialog->width() <= most.width() && dialog->height() <= most.height()) return;
    const QSize asked = dialog->size();
    const QSize least = smallest(dialog->layout());
    int bar = 0;
    // Une boîte de réglage fait défiler elle-même ses réglages (AdjustDialog::fitScreen)
    if ((least.width() > most.width() || least.height() > most.height()) && !qobject_cast<AdjustDialog*>(dialog) && !dialog->findChild<QWidget*>(QStringLiteral("dialogScroll"))) {
        wrap(dialog);
        bar = dialog->style()->pixelMetric(QStyle::PM_ScrollBarExtent);
        dialog->layout()->activate();
    }
    dialog->setMinimumSize(dialog->minimumSize().boundedTo(most));
    dialog->resize((asked + QSize(bar, 0)).boundedTo(most));
}

void fitWindow(QWidget* window)
{
    const QSize most = room(window);
    if (window->isMaximized() || (window->width() <= most.width() && window->height() <= most.height())) return;
    window->resize(window->size().boundedTo(most)); // sa taille une fois restaurée
    window->setWindowState(window->windowState() | Qt::WindowMaximized);
}

void install(QObject* app) { app->installEventFilter(new Guard(app)); }

Scroll::Scroll(QWidget* content, QWidget* parent) : QScrollArea(parent)
{
    setWidgetResizable(true);
    setFrameShape(QFrame::NoFrame);
    setWidget(content);
}

QSize Scroll::sizeHint() const
{
    const QSize all = widget()->sizeHint().expandedTo(widget()->minimumSizeHint()), most = room(window()) - QSize(0, 100);
    const int bar = all.height() > most.height() ? verticalScrollBar()->sizeHint().width() : 0;
    return QSize(all.width() + bar, std::min(all.height(), most.height()));
}

QSize Scroll::minimumSizeHint() const
{
    const int bar = verticalScrollBar()->sizeHint().width();
    const QSize all = widget()->minimumSizeHint() + QSize(bar, 0), most = room(window()) - QSize(40, 100);
    return QSize(std::min(all.width(), std::max(200, most.width())), std::min(all.height(), 160));
}

bool Scroll::eventFilter(QObject* o, QEvent* e)
{
    if (o == widget() && e->type() == QEvent::LayoutRequest) updateGeometry(); // une ligne montrée ou cachée
    return QScrollArea::eventFilter(o, e);
}
} // namespace screenfit
