#include "fieldcalc.h"

#include "core/numexpr.h"
#include "unitspin.h"

#include <QAbstractButton>
#include <QApplication>
#include <QComboBox>
#include <QDialogButtonBox>
#include <QKeyEvent>
#include <QRegularExpression>
#include <QSpinBox>
#include <QValidator>

#include <algorithm>
#include <cmath>

namespace {

constexpr QChar kMinus(0x2212), kTimes(0x00D7), kOver(0x00F7);

// Le texte a-t-il l'allure d'un calcul, même inachevé ? Un signe seul en tête est celui d'un nombre, sauf le plus
bool looksLikeSum(QStringView text, const QLocale& locale)
{
    text = text.trimmed();
    const bool comma = locale.decimalPoint() == QLatin1String(",");
    bool found = false;
    for (qsizetype i = 0; i < text.size(); ++i) {
        const QChar c = text[i];
        const bool minus = c == QLatin1Char('-') || c == kMinus;
        const bool over = c == QLatin1Char('*') || c == QLatin1Char('/') || c == QLatin1Char('^') || c == kTimes || c == kOver;
        if (over && i == 0) return false;
        if (over || c == QLatin1Char('+') || c == QLatin1Char('(') || c == QLatin1Char(')') || (minus && i > 0)) found = true;
        else if (!minus && !(c >= QLatin1Char('0') && c <= QLatin1Char('9')) && c != QLatin1Char('.') && !(comma && c == QLatin1Char(',')) && !c.isSpace()) return false;
    }
    return found;
}

// Un nombre seul, même hors de la plage ou trop précis pour le champ : il peut encore devenir un calcul. Le signe moins
// vaut dans un champ qui a des valeurs négatives ; le signe décimal est celui de la région, l'autre se perd (#28391)
bool looksLikeNumber(QStringView text, const QLocale& locale, bool negative = true)
{
    text = text.trimmed();
    if (negative && (text.startsWith(QLatin1Char('-')) || text.startsWith(kMinus))) text = text.sliced(1).trimmed();
    int points = 0, digits = 0;
    for (qsizetype i = 0; i < text.size(); ++i) {
        const QChar c = text[i];
        if (c >= QLatin1Char('0') && c <= QLatin1Char('9')) ++digits;
        else if (locale.decimalPoint() == c) ++points;
        else return false;
    }
    return digits && points <= 1;
}

std::optional<double> valueOf(QString text, const QLocale& locale)
{
    if (!looksLikeSum(text, locale) && !looksLikeNumber(text, locale)) return std::nullopt;
    text.replace(kMinus, QLatin1Char('-')).replace(kTimes, QLatin1Char('*')).replace(kOver, QLatin1Char('/')).replace(QLatin1Char(','), QLatin1Char('.'));
    text.remove(QRegularExpression(QStringLiteral("\\s"))); // « 1 234 »
    return img::evaluateArithmetic(text.toStdString());
}

QString withoutUnit(const QAbstractSpinBox* field, QString text)
{
    const auto* whole = qobject_cast<const QSpinBox*>(field);
    const auto* real = qobject_cast<const QDoubleSpinBox*>(field);
    const QString prefix = whole ? whole->prefix() : real ? real->prefix() : QString(), suffix = whole ? whole->suffix() : real ? real->suffix() : QString();
    if (!prefix.isEmpty() && text.startsWith(prefix)) text.remove(0, prefix.size());
    if (const QString unit = suffix.trimmed(); !unit.isEmpty() && text.trimmed().endsWith(unit)) text = text.trimmed().chopped(unit.size());
    return text;
}

// Les règles du champ, puis un calcul : ses signes et ses parenthèses se tapent, comme un premier nombre au-delà de la limite
// (« 1920/2 » dans un champ limité à 1000), que la validation ramène dans la plage
class SumValidator final : public QValidator {
public:
    SumValidator(QAbstractSpinBox* field, const QValidator* own) : QValidator(field), field_(field), own_(own) {}
    State validate(QString& text, int& pos) const override
    {
        const State state = own_ ? own_->validate(text, pos) : Acceptable;
        if (state != Invalid) return state;
        const QString typed = withoutUnit(field_, text);
        const auto* whole = qobject_cast<const QSpinBox*>(field_);
        const auto* real = qobject_cast<const QDoubleSpinBox*>(field_);
        const bool below = whole ? whole->minimum() < 0 : real && real->minimum() < 0;
        return looksLikeSum(typed, field_->locale()) || looksLikeNumber(typed, field_->locale(), below) ? Intermediate : Invalid;
    }
    void fixup(QString& text) const override
    {
        if (own_) own_->fixup(text);
    }

private:
    QAbstractSpinBox* field_;
    QPointer<const QValidator> own_;
};

QLineEdit* editOf(QWidget* field) { return field->findChild<QLineEdit*>(QString(), Qt::FindDirectChildrenOnly); }

bool counts(const QAbstractSpinBox* field)
{
    const auto* whole = qobject_cast<const QSpinBox*>(field);
    return !field->isReadOnly() && ((whole && whole->displayIntegerBase() == 10) || qobject_cast<const QDoubleSpinBox*>(field));
}

void allowSums(QAbstractSpinBox* field)
{
    QLineEdit* edit = editOf(field);
    if (edit && counts(field) && !dynamic_cast<const SumValidator*>(edit->validator())) edit->setValidator(new SumValidator(field, edit->validator()));
}

// Une liste modifiable (« 12+2 pt ») : son unité reste
bool settleCombo(QComboBox* combo)
{
    static const QRegularExpression parts(QStringLiteral("^(.*[\\d)])(\\s*[^\\d()]*)$"));
    const auto m = parts.match(combo->currentText());
    const auto v = m.hasMatch() ? valueOf(m.captured(1), combo->locale()) : std::nullopt;
    if (!v) return false;
    QLocale numbers = combo->locale();
    numbers.setNumberOptions(QLocale::OmitGroupSeparator);
    combo->setEditText(numbers.toString(std::round(*v * 100) / 100, 'g', 8) + m.captured(2));
    return true;
}

} // namespace

void FieldCalc::install()
{
    static QPointer<FieldCalc> only;
    if (!only) qApp->installEventFilter(only = new FieldCalc(qApp));
}

bool FieldCalc::settle(QWidget* widget)
{
    if (auto* combo = qobject_cast<QComboBox*>(widget)) return combo->isEditable() && combo->property("scrubMax").isValid() && settleCombo(combo);
    auto* field = qobject_cast<QAbstractSpinBox*>(widget);
    QLineEdit* edit = field && counts(field) ? editOf(field) : nullptr;
    if (!edit) return false;
    QString text = edit->text();
    int pos = 0;
    const auto state = field->validate(text, pos);
    if (state == QValidator::Acceptable) return false;
    if (auto* lengths = dynamic_cast<UnitSpin*>(field)) // « 2 in + 10 » : les longueurs aussi
        if (const auto px = lengths->calculated(edit->text())) {
            lengths->setValue(*px);
            return true;
        }
    const QString typedText = withoutUnit(field, edit->text());
    if (state != QValidator::Invalid && looksLikeNumber(typedText, field->locale())) return false; // un nombre seul que le champ juge lui-même
    const auto v = valueOf(typedText, field->locale());
    if (!v) return false;
    auto* whole = qobject_cast<QSpinBox*>(field);
    auto* real = qobject_cast<QDoubleSpinBox*>(field);
    const QString prefix = whole ? whole->prefix() : real->prefix(), suffix = whole ? whole->suffix() : real->suffix();
    const auto shown = [&](double value) {
        QLocale numbers = field->locale();
        numbers.setNumberOptions(QLocale::OmitGroupSeparator);
        return prefix + numbers.toString(real ? value : std::round(value), 'f', real ? real->decimals() : 0) + suffix;
    };
    // Le résultat suit les règles d'un nombre tapé, son alerte comprise ; un champ sans règle prend sa limite
    QString typed = shown(*v);
    pos = 0;
    if (QString check = typed; field->validate(check, pos) != QValidator::Acceptable) {
        QString fixed = typed;
        field->fixup(fixed);
        typed = fixed != typed ? fixed : shown(std::clamp(*v, whole ? double(whole->minimum()) : real->minimum(), whole ? double(whole->maximum()) : real->maximum()));
    }
    edit->setText(typed);
    return true;
}

// Dans les boîtes et les panneaux, Maj + flèche avance de dix pas ; Ctrl + flèche d'un dixième dans un champ décimal, et ne change
// rien dans un champ entier (PhotoCraft #11825). La barre d'options a ses propres règles
static bool stepped(QAbstractSpinBox* field, const QKeyEvent& key)
{
    const bool up = key.key() == Qt::Key_Up;
    const auto mods = key.modifiers() & (Qt::ShiftModifier | Qt::ControlModifier | Qt::AltModifier | Qt::MetaModifier);
    if ((!up && key.key() != Qt::Key_Down) || (mods != Qt::ShiftModifier && mods != Qt::ControlModifier) || field->isReadOnly()) return false;
    auto* real = qobject_cast<QDoubleSpinBox*>(field);
    if (!real && !qobject_cast<QSpinBox*>(field)) return false;
    for (const QWidget* w = field->parentWidget(); w; w = w->parentWidget())
        if (w->inherits("OptionsBar")) return false;
    if (mods == Qt::ShiftModifier) {
        if (field->property("ownShiftArrows").toBool()) return false;
        field->interpretText();
        field->stepBy(up ? 10 : -10);
    } else {
        if (!real || real->decimals() == 0) return true;
        field->interpretText();
        const double step = std::max(real->singleStep() / 10, std::pow(10., -real->decimals()));
        real->setValue((std::round(real->value() / step) + (up ? 1 : -1)) * step);
    }
    field->selectAll();
    return true;
}

bool FieldCalc::eventFilter(QObject* object, QEvent* event)
{
    const auto type = event->type();
    // La lettre d'accès ou le clic d'un bouton qui ne prend pas le clavier : la valeur du champ est lue sans qu'il l'ait perdu
    if (type == QEvent::Shortcut || type == QEvent::MouseButtonPress) {
        auto* button = qobject_cast<QAbstractButton*>(object);
        auto* box = button ? qobject_cast<QDialogButtonBox*>(button->parentWidget()) : nullptr;
        const bool cancels = box && box->buttonRole(button) == QDialogButtonBox::RejectRole;
        if (button && !cancels && !(type == QEvent::MouseButtonPress && (button->focusPolicy() & Qt::ClickFocus)))
            if (QWidget* focus = QApplication::focusWidget(); focus && focus->window() == button->window()) settle(focus);
    }
    // Les flèches du champ et la molette partent du résultat
    if ((type == QEvent::MouseButtonPress || type == QEvent::Wheel) && qobject_cast<QAbstractSpinBox*>(object)) settle(static_cast<QWidget*>(object));
    if (type != QEvent::FocusIn && type != QEvent::FocusOut && type != QEvent::KeyPress) return false;
    auto* spin = qobject_cast<QAbstractSpinBox*>(object);
    auto* combo = spin ? nullptr : qobject_cast<QComboBox*>(object);
    if (!spin && !combo) return false;
    if (type == QEvent::FocusOut) {
        if (static_cast<QFocusEvent*>(event)->reason() != Qt::PopupFocusReason) settle(static_cast<QWidget*>(object));
        return false;
    }
    if (spin) allowSums(spin);
    if (type == QEvent::KeyPress) switch (static_cast<QKeyEvent*>(event)->key()) {
        case Qt::Key_Return: case Qt::Key_Enter: case Qt::Key_Tab: case Qt::Key_Backtab: case Qt::Key_Up: case Qt::Key_Down:
            settle(static_cast<QWidget*>(object));
            if (spin && stepped(spin, *static_cast<QKeyEvent*>(event))) return true;
            break;
        default: break;
        }
    return false;
}
