#include "valuescrub.h"

#include <QApplication>
#include <QBoxLayout>
#include <QComboBox>
#include <QCursor>
#include <QDoubleSpinBox>
#include <QElapsedTimer>
#include <QFormLayout>
#include <QGridLayout>
#include <QKeyEvent>
#include <QLabel>
#include <QLineEdit>
#include <QLocale>
#include <QMouseEvent>
#include <QRegularExpression>
#include <QScreen>
#include <QScrollArea>
#include <QScrollBar>
#include <QSlider>
#include <QToolBar>
#include <QWheelEvent>

#include <algorithm>
#include <cmath>
#include <optional>

namespace {

constexpr double kThreshold = 3; // pixels avant qu'un appui devienne un glissement

// Nombre en tête d'une liste modifiable (« 12 pt »), et ce qui le suit
std::optional<double> comboNumber(const QComboBox* c, QString* unit = nullptr)
{
    static const QRegularExpression number(QStringLiteral("^\\s*([-+\x{2212}]?\\d+(?:[.,]\\d+)?)(.*)$"));
    const QRegularExpressionMatch m = number.match(c->currentText());
    if (!m.hasMatch()) return std::nullopt;
    if (unit) *unit = m.captured(2);
    return m.captured(1).replace(QLatin1Char(','), QLatin1Char('.')).replace(QChar(0x2212), QLatin1Char('-')).toDouble();
}

// Champ numérique réglable : zone à flèches, ou liste modifiable qui a donné sa plage
QWidget* asField(QWidget* w)
{
    if (qobject_cast<QAbstractSpinBox*>(w)) return w;
    const auto* c = qobject_cast<QComboBox*>(w);
    return c && c->isEditable() && c->property("scrubMax").isValid() ? w : nullptr;
}

bool numeric(const QWidget* f)
{
    if (!f || !f->isEnabled()) return false;
    if (const auto* c = qobject_cast<const QComboBox*>(f)) return c->property("scrubMax").isValid() && comboNumber(c).has_value();
    const auto* s = qobject_cast<const QAbstractSpinBox*>(f);
    return s && !s->isReadOnly() && (qobject_cast<const QSpinBox*>(f) || qobject_cast<const QDoubleSpinBox*>(f));
}

double valueOf(const QWidget* f)
{
    if (const auto* d = qobject_cast<const QDoubleSpinBox*>(f)) return d->value();
    if (const auto* i = qobject_cast<const QSpinBox*>(f)) return i->value();
    return comboNumber(qobject_cast<const QComboBox*>(f)).value_or(0);
}

void setValueOf(QWidget* f, double v)
{
    if (auto* d = qobject_cast<QDoubleSpinBox*>(f)) d->setValue(v);
    else if (auto* i = qobject_cast<QSpinBox*>(f)) i->setValue(static_cast<int>(std::lround(v)));
    else if (auto* c = qobject_cast<QComboBox*>(f)) {
        QString unit;
        comboNumber(c, &unit);
        const QString text = QLocale().toString(std::round(v * 100) / 100, 'g', 8).remove(QLocale().groupSeparator()) + unit;
        if (text == c->currentText()) return;
        c->setEditText(text);
        QMetaObject::invokeMethod(c->lineEdit(), "editingFinished", Qt::DirectConnection); // la liste lit sa valeur à ce signal
    }
}

// Ce que le champ sait montrer : la fraction qu'Alt laisse est abandonnée, jamais arrondie au-dessus (PhotoCraft #19750)
double wholeFor(const QWidget* f, double v)
{
    const auto* d = qobject_cast<const QDoubleSpinBox*>(f);
    if (!d && !qobject_cast<const QSpinBox*>(f)) return v;
    const double scale = std::pow(10.0, d ? d->decimals() : 0);
    return std::trunc(v * scale + std::copysign(1e-6, v)) / scale; // 20 + 30 × 0,1 fait 23
}

std::pair<double, double> rangeOf(const QWidget* f)
{
    if (const auto* d = qobject_cast<const QDoubleSpinBox*>(f)) return {d->minimum(), d->maximum()};
    if (const auto* i = qobject_cast<const QSpinBox*>(f)) return {i->minimum(), i->maximum()};
    return {f->property("scrubMin").toDouble(), f->property("scrubMax").toDouble()};
}

// Champ d'un élément de mise en page : lui-même, ou le premier champ du conteneur
QWidget* fieldIn(QLayoutItem* item)
{
    if (!item) return nullptr;
    if (QWidget* w = item->widget()) {
        if (QWidget* f = asField(w)) return f;
        if (qobject_cast<QLabel*>(w)) return nullptr;
        return w->metaObject() == &QWidget::staticMetaObject ? w->findChild<QAbstractSpinBox*>() : nullptr;
    }
    if (QLayout* l = item->layout())
        for (int i = 0; i < l->count(); ++i) {
            if (auto* f = fieldIn(l->itemAt(i))) return f;
            if (l->itemAt(i)->widget() && !qobject_cast<QSlider*>(l->itemAt(i)->widget())) return nullptr;
        }
    return nullptr;
}

bool skipped(QLayoutItem* item) { return !item || item->spacerItem() || qobject_cast<QSlider*>(item->widget()); }

// La mise en page qui contient w, et sa place
QLayout* layoutOf(QLayout* root, const QWidget* w, int& index)
{
    if (!root) return nullptr;
    for (int i = 0; i < root->count(); ++i) {
        QLayoutItem* item = root->itemAt(i);
        if (item->widget() == w) {
            index = i;
            return root;
        }
        if (QLayout* found = layoutOf(item->layout(), w, index)) return found;
    }
    return nullptr;
}

bool inOptions(const QWidget* field)
{
    for (const QWidget* p = field; p; p = p->parentWidget())
        if (qobject_cast<const QToolBar*>(p)) return true;
    return false;
}

// Le réglage que la molette changerait sous le pointeur : champ, liste fermée ou curseur
QWidget* wheeled(QWidget* w)
{
    for (; w && !w->isWindow() && !qobject_cast<QAbstractScrollArea*>(w); w = w->parentWidget())
        if (qobject_cast<QAbstractSpinBox*>(w) || qobject_cast<QComboBox*>(w) || (qobject_cast<QAbstractSlider*>(w) && !qobject_cast<QScrollBar*>(w))) return w;
    return nullptr;
}

// Un panneau que l'on fait défiler continue quand un réglage passe sous le pointeur : la molette ne règle que celui sur lequel
// son mouvement a commencé, des crans espacés de moins de 0,3 s (PhotoCraft #11353)
bool scrollsPast(QObject* object, QWheelEvent* e)
{
    static QElapsedTimer last;
    static QPointer<QWidget> owner;
    static QPointF at;
    auto* w = qobject_cast<QWidget*>(object);
    if (!w) return false;
    QWidget* field = wheeled(w);
    // Le même cran repasse ici pour chaque parent : le mouvement garde ce que le premier a trouvé
    const bool runs = last.isValid() && last.elapsed() < 300 && (e->globalPosition() - at).manhattanLength() < 8;
    if (!runs) owner = field;
    last.start();
    at = e->globalPosition();
    if (!field || field == owner) return false;
    for (QWidget* p = field->parentWidget(); p; p = p->isWindow() ? nullptr : p->parentWidget())
        if (const auto* area = qobject_cast<QScrollArea*>(p)) return area->verticalScrollBar()->maximum() > area->verticalScrollBar()->minimum();
    return false;
}

} // namespace

void ValueScrub::makeScrubbable(QComboBox* combo, double min, double max)
{
    combo->setProperty("scrubMin", min);
    combo->setProperty("scrubMax", max);
}

void ValueScrub::install()
{
    if (qApp->findChild<ValueScrub*>(QString(), Qt::FindDirectChildrenOnly)) return;
    qApp->installEventFilter(new ValueScrub(qApp));
}

ValueScrub* ValueScrub::current()
{
    auto* scrub = qApp->findChild<ValueScrub*>(QString(), Qt::FindDirectChildrenOnly);
    return scrub && scrub->active_ ? scrub : nullptr;
}

QWidget* ValueScrub::fieldOf(const QLabel* label)
{
    if (!label || !label->parentWidget() || label->wordWrap() || label->openExternalLinks()) return nullptr;
    if (QWidget* f = asField(label->buddy())) return numeric(f) ? f : nullptr;
    int at = 0;
    QLayout* layout = layoutOf(label->parentWidget()->layout(), label, at);
    QWidget* found = nullptr;
    if (auto* form = qobject_cast<QFormLayout*>(layout)) {
        int row = 0;
        QFormLayout::ItemRole role;
        form->getItemPosition(at, &row, &role);
        if (role == QFormLayout::LabelRole) found = fieldIn(form->itemAt(row, QFormLayout::FieldRole));
    } else if (auto* grid = qobject_cast<QGridLayout*>(layout)) {
        int row = 0, col = 0, rows = 0, cols = 0;
        grid->getItemPosition(at, &row, &col, &rows, &cols);
        for (int c = col + cols; c < grid->columnCount() && !found; ++c) {
            QLayoutItem* item = grid->itemAtPosition(row, c);
            if (skipped(item)) continue;
            found = fieldIn(item);
            break;
        }
        if (!found && col > 0) found = fieldIn(grid->itemAtPosition(row, col - 1)); // unité à droite du champ
    } else if (qobject_cast<QBoxLayout*>(layout)) {
        for (int i = at + 1; i < layout->count() && !found; ++i) {
            if (skipped(layout->itemAt(i))) continue;
            found = fieldIn(layout->itemAt(i));
            break;
        }
        if (at > 0) {
            // Une unité (« px », « % ») règle le champ qui la précède
            QWidget* before = asField(layout->itemAt(at - 1)->widget());
            if (before && (!found || label->text().trimmed().size() <= 3)) found = before;
        }
    }
    return numeric(found) ? found : nullptr;
}

// Pas d'un pixel de glissement : celui du champ, ou un centième sur une plage de 10 ou moins (règle de PhotoCraft)
double ValueScrub::stepOf(const QWidget* field)
{
    if (const QVariant own = field->property("scrubStep"); own.isValid()) return own.toDouble();
    const auto* d = qobject_cast<const QDoubleSpinBox*>(field);
    if (!d) {
        const auto* i = qobject_cast<const QSpinBox*>(field);
        return i ? i->singleStep() : 1;
    }
    if (d->decimals() > 0 && d->maximum() - d->minimum() <= 10) return std::min(d->singleStep(), std::max(0.01, std::pow(10.0, -d->decimals())));
    return d->singleStep();
}

void ValueScrub::start()
{
    active_ = true;
    origin_ = value_ = valueOf(field_);
    if (const QVariant from = field_->property("scrubStart"); from.isValid()) value_ = from.toDouble();
    QApplication::setOverrideCursor(Qt::SizeHorCursor);
}

void ValueScrub::move(QPointF global, Qt::KeyboardModifiers mods)
{
    const double speed = mods & Qt::ShiftModifier ? 10 : mods & Qt::AltModifier ? 0.1 : 1;
    const auto [lo, hi] = rangeOf(field_);
    value_ = std::clamp(value_ + (global.x() - last_.x()) * stepOf(field_) * speed, lo, hi);
    last_ = global;
    setValueOf(field_, wholeFor(field_, value_));
}

void ValueScrub::finish(bool cancel)
{
    const bool scrubbed = active_;
    if (scrubbed) {
        active_ = false;
        QApplication::restoreOverrideCursor();
        if (QPointer<QWidget> f = field_) {
            if (cancel) setValueOf(f, origin_);
            if (qobject_cast<QAbstractSpinBox*>(f)) QMetaObject::invokeMethod(f, "editingFinished", Qt::DirectConnection);
            // Un glissement ne met pas le champ en édition : le clavier revient où il était
            if (f && f->hasFocus()) {
                if (focusBefore_ && focusBefore_ != f) focusBefore_->setFocus();
                else f->clearFocus();
            }
        }
    }
    field_ = nullptr;
    source_ = nullptr;
    if (scrubbed) emit finished();
}

bool ValueScrub::eventFilter(QObject* object, QEvent* event)
{
    switch (event->type()) {
    case QEvent::FocusIn:
        if (QWidget* f = asField(qobject_cast<QWidget*>(object)); f && !active_ && f != editing_) editing_ = nullptr;
        break;
    case QEvent::FocusOut:
        if (object == editing_ && static_cast<QFocusEvent*>(event)->reason() != Qt::PopupFocusReason) editing_ = nullptr;
        if (auto* w = qobject_cast<QWidget*>(object); w && !field_) focusBefore_ = w;
        break;
    case QEvent::KeyPress:
        if (active_ && static_cast<QKeyEvent*>(event)->key() == Qt::Key_Escape) {
            finish(true);
            return true;
        }
        if (QWidget* f = asField(qobject_cast<QWidget*>(object)); f && !static_cast<QKeyEvent*>(event)->text().isEmpty()) editing_ = f;
        break;
    case QEvent::Wheel:
        if (!scrollsPast(object, static_cast<QWheelEvent*>(event))) break;
        event->ignore(); // le cran va au panneau
        return true;
    case QEvent::Enter:
        if (auto* label = qobject_cast<QLabel*>(object)) {
            if (fieldOf(label)) label->setCursor(Qt::SizeHorCursor);
            else if (label->cursor().shape() == Qt::SizeHorCursor) label->unsetCursor();
        }
        break;
    case QEvent::MouseButtonPress: {
        auto* e = static_cast<QMouseEvent*>(event);
        if (active_) return true;
        field_ = nullptr;
        if (e->button() != Qt::LeftButton) break;
        if (auto* label = qobject_cast<QLabel*>(object)) {
            field_ = fieldOf(label);
            if (!field_) break;
        } else if (auto* line = qobject_cast<QLineEdit*>(object)) {
            QWidget* f = asField(line->parentWidget());
            // Barre d'options : glisser sur le champ y choisit du texte, seul son libellé règle la valeur (PhotoCraft #16814)
            if (!numeric(f) || f == editing_ || inOptions(f)) break;
            field_ = f;
        } else break;
        source_ = static_cast<QWidget*>(object);
        press_ = last_ = e->globalPosition();
        return qobject_cast<QLabel*>(object) != nullptr; // le champ place son curseur de texte
    }
    case QEvent::MouseMove: {
        if (!field_ || object != source_) break;
        auto* e = static_cast<QMouseEvent*>(event);
        if (!(e->buttons() & Qt::LeftButton)) {
            finish(false);
            break;
        }
        if (!active_) {
            if (std::abs(e->globalPosition().x() - press_.x()) < kThreshold) return true;
            start();
        }
        move(e->globalPosition(), e->modifiers());
        // Au bord de l'écran, le pointeur repart de l'autre côté (Wayland ne le permet pas : il s'y arrête)
        if (const QScreen* screen = QGuiApplication::screenAt(last_.toPoint());
            screen && (QGuiApplication::platformName() == QLatin1String("xcb") || QGuiApplication::platformName() == QLatin1String("windows"))) {
            const QRect g = screen->geometry();
            const int x = static_cast<int>(last_.x());
            if (x <= g.left() || x >= g.right()) {
                const QPoint to(x <= g.left() ? g.right() - 2 : g.left() + 2, static_cast<int>(last_.y()));
                QCursor::setPos(to);
                last_ = to;
            }
        }
        return true;
    }
    case QEvent::MouseButtonRelease: {
        if (!field_ || object != source_ || static_cast<QMouseEvent*>(event)->button() != Qt::LeftButton) break;
        const bool scrubbed = active_, label = qobject_cast<QLabel*>(object);
        QPointer<QWidget> f = field_;
        finish(false);
        // Dans la barre d'options, glisser sur le libellé laisse aussi le champ en édition : la molette, les flèches et la
        // frappe continuent depuis la valeur obtenue (PhotoCraft #27194)
        if (scrubbed && !(label && f && inOptions(f))) return true;
        editing_ = f;
        if (label) { // un clic sur le libellé met le champ en édition, tout choisi
            f->setFocus(Qt::MouseFocusReason);
            if (auto* spin = qobject_cast<QAbstractSpinBox*>(f)) spin->selectAll();
            else if (auto* combo = qobject_cast<QComboBox*>(f)) combo->lineEdit()->selectAll();
            return true;
        }
        break;
    }
    default: break;
    }
    return false;
}
