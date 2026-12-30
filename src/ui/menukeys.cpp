#include "menukeys.h"

#include <QApplication>
#include <QKeyEvent>
#include <QLineEdit>
#include <QMenu>
#include <QMenuBar>

#include <algorithm>
#include <vector>

namespace {

bool usable(QChar c) { return c.unicode() < 128 && c.isLetterOrNumber(); }

QString shownLabel(const QAction* a) { return a->text().section(QLatin1Char('\t'), 0, 0); }

// Le rang, dans le libellé, de la lettre marquée par « & » ; -1 sans elle (« && » est un caractère)
qsizetype markAt(const QString& label)
{
    for (qsizetype i = 0; i + 1 < label.size(); ++i)
        if (label[i] == QLatin1Char('&')) {
            if (label[i + 1] != QLatin1Char('&')) return i + 1;
            ++i;
        }
    return -1;
}

QChar letterOf(const QKeyEvent& key)
{
    const int k = key.key();
    return (k >= Qt::Key_A && k <= Qt::Key_Z) || (k >= Qt::Key_0 && k <= Qt::Key_9) ? QChar(k) : QChar();
}

} // namespace

MenuKeys::MenuKeys(QMenuBar* bar) : QObject(bar), bar_(bar) { qApp->installEventFilter(this); }

QHash<const QAction*, QChar> MenuKeys::letters(const QList<QAction*>& rows)
{
    // Les lettres de Photoshop pour les titres anglais, là où la première libre en est une autre
    static const QHash<QString, QChar> kTitles{{QStringLiteral("Type"), QLatin1Char('Y')}, {QStringLiteral("Filter"), QLatin1Char('T')}, {QStringLiteral("View"), QLatin1Char('V')},
                                               {QStringLiteral("Window"), QLatin1Char('W')}, {QStringLiteral("Help"), QLatin1Char('H')}};
    QHash<const QAction*, QChar> out;
    QString taken;
    std::vector<const QAction*> open;
    for (const QAction* a : rows) {
        if (a->isSeparator() || !a->isVisible()) continue;
        const QString label = shownLabel(a);
        const qsizetype mark = markAt(label);
        const QChar own = mark >= 0 ? label[mark].toUpper() : a->menu() ? kTitles.value(label) : QChar();
        if (own.isNull() || (mark < 0 && taken.contains(own))) {
            open.push_back(a);
            continue;
        }
        out.insert(a, own);
        taken += own;
    }
    for (const QAction* a : open) {
        const QString label = shownLabel(a);
        for (const bool starts : {true, false}) {
            const auto at = std::ranges::find_if(label, [&](const QChar& c) {
                const qsizetype i = &c - label.constData();
                return usable(c) && !taken.contains(c.toUpper()) && (!starts || i == 0 || !label[i - 1].isLetterOrNumber());
            });
            if (at == label.end()) continue;
            out.insert(a, at->toUpper());
            taken += at->toUpper();
            break;
        }
    }
    return out;
}

QString MenuKeys::marked(const QString& label, QChar letter)
{
    if (letter.isNull() || markAt(label) >= 0) return label;
    qsizetype at = -1;
    for (qsizetype i = 0; i < label.size() && label[i] != QLatin1Char('\t'); ++i) {
        if (label[i].toUpper() != letter) continue;
        if (at < 0) at = i;
        if (i > 0 && label[i - 1].isLetterOrNumber()) continue;
        at = i;
        break;
    }
    return at < 0 ? label : QString(label).insert(at, QLatin1Char('&'));
}

MenuKeys* MenuKeys::of(const QWidget* menu)
{
    for (const QWidget* w = menu; w; w = w->parentWidget())
        if (qobject_cast<const QMenuBar*>(w)) return w->findChild<MenuKeys*>(QString(), Qt::FindDirectChildrenOnly);
        else if (!qobject_cast<const QMenu*>(w)) break;
    return nullptr;
}

bool MenuKeys::underlines() const { return alt_ || bar_->hasFocus() || (led_ && QApplication::activePopupWidget()); }

void MenuKeys::hold(bool alt)
{
    if (alt_ == alt) return;
    alt_ = alt;
    bar_->update();
    if (QWidget* popup = QApplication::activePopupWidget()) popup->update();
}

bool MenuKeys::open(QAction* title)
{
    if (!title->isEnabled() || !title->menu()) return false;
    while (QWidget* popup = QApplication::activePopupWidget()) {
        popup->close();
        if (QApplication::activePopupWidget() == popup) return false;
    }
    led_ = true;
    bar_->setActiveAction(title);
    QMenu* menu = title->menu();
    if (!menu->isVisible()) return true;
    for (QAction* a : menu->actions())
        if (a->isVisible() && a->isEnabled() && !a->isSeparator()) {
            if (!a->menu()) menu->setActiveAction(a); // un sous-menu s'ouvrirait aussitôt
            break;
        }
    return true;
}

// Une seule ligne porte la lettre : elle part, ou son sous-menu s'ouvre. Plusieurs : le choix passe de l'une à l'autre, et
// Entrée la lance (PhotoCraft #28268)
bool MenuKeys::run(QMenu* menu, QChar letter)
{
    const auto marks = letters(menu->actions());
    QList<QAction*> rows;
    for (QAction* a : menu->actions())
        if (marks.value(a) == letter && a->isEnabled()) rows << a;
    if (rows.isEmpty()) return marks.values().contains(letter); // sa ligne est grisée
    led_ = true;
    if (rows.size() > 1) {
        menu->setActiveAction(rows[(rows.indexOf(menu->activeAction()) + 1) % rows.size()]);
        return true;
    }
    menu->setActiveAction(rows.front());
    QKeyEvent enter(QEvent::KeyPress, Qt::Key_Return, Qt::NoModifier);
    QCoreApplication::sendEvent(menu, &enter);
    return true;
}

bool MenuKeys::eventFilter(QObject* object, QEvent* event)
{
    switch (event->type()) {
    case QEvent::MouseButtonPress: led_ = false; return false;
    case QEvent::ApplicationDeactivate: hold(false); return false;
    case QEvent::Wheel:
        // Alt + molette zoome : Alt relâché ensuite ne donne pas le clavier à la barre (PhotoCraft #8679)
        if (alt_) {
            QEvent used(QEvent::Shortcut);
            static_cast<QObject*>(bar_)->eventFilter(this, &used);
        }
        return false;
    case QEvent::KeyRelease:
        if (static_cast<QKeyEvent*>(event)->key() == Qt::Key_Alt) hold(false);
        return false;
    case QEvent::ShortcutOverride: case QEvent::KeyPress: break;
    default: return false;
    }
    auto* key = static_cast<QKeyEvent*>(event);
    const Qt::KeyboardModifiers mods = key->modifiers() & ~Qt::KeypadModifier;
    if (key->key() == Qt::Key_Alt) {
        if (mods == Qt::AltModifier || mods == Qt::NoModifier) hold(true);
        return false;
    }
    if (!object->isWidgetType() || !bar_->isVisible() || bar_->isNativeMenuBar() || !bar_->isEnabled()) return false;
    const QChar letter = letterOf(*key);
    const bool plain = mods == Qt::NoModifier, withAlt = mods == Qt::AltModifier;
    // La barre a le clavier : ses lettres passent avant les raccourcis des outils
    if (event->type() == QEvent::ShortcutOverride) {
        if (bar_->hasFocus() && plain && !letter.isNull()) event->accept();
        return false;
    }
    if (QApplication::activeModalWidget()) return false;
    const auto title = [&]() -> QAction* {
        const auto marks = letters(bar_->actions());
        for (QAction* a : bar_->actions())
            if (!letter.isNull() && marks.value(a) == letter) return a;
        return nullptr;
    };
    if (QWidget* popup = QApplication::activePopupWidget()) {
        auto* menu = qobject_cast<QMenu*>(popup);
        if (!menu || of(menu) != this || letter.isNull()) return false;
        if (qobject_cast<QLineEdit*>(object) || qobject_cast<QLineEdit*>(menu->focusWidget())) return false; // la recherche du menu Aide
        if (withAlt) {
            QAction* a = title();
            return a && open(a);
        }
        return plain && run(menu, letter);
    }
    const QWidget* active = QApplication::activeWindow();
    if (active && (active->windowType() == Qt::Tool || active->objectName() == QLatin1String("floatingDocument")) && active->parentWidget()) active = active->parentWidget()->window(); // une fenêtre flottante
    if (active != bar_->window() || QApplication::mouseButtons() != Qt::NoButton) return false;
    if (key->key() == Qt::Key_F10 && plain && !bar_->hasFocus()) {
        // Le même chemin qu'un appui bref sur Alt
        for (const auto type : {QEvent::ShortcutOverride, QEvent::KeyPress, QEvent::KeyRelease}) {
            QKeyEvent alt(type, Qt::Key_Alt, type == QEvent::KeyRelease ? Qt::NoModifier : Qt::AltModifier);
            QCoreApplication::sendEvent(bar_->window(), &alt);
        }
        return true;
    }
    if (!withAlt && !(plain && bar_->hasFocus())) return false;
    QAction* a = title();
    return a && open(a);
}
