#include "typefields.h"

#include <QAbstractItemView>
#include <QCoreApplication>
#include <QFontComboBox>
#include <QKeyEvent>
#include <QLineEdit>
#include <QLocale>
#include <QMessageBox>

#include <algorithm>
#include <cmath>
#include <utility>

namespace TypeFields {

SizeEntry readSize(QString text, double dpi)
{
    text = text.trimmed().toLower();
    double scale = 1;
    for (const auto& [unit, factor] : {std::pair{"pt", 1.0}, {"px", 72.0 / std::max(1.0, dpi)}, {"in", 72.0}, {"po", 72.0},
                                      {"cm", 72.0 / 2.54}, {"mm", 72.0 / 25.4}, {"pc", 12.0}}) {
        if (!text.endsWith(QLatin1String(unit))) continue;
        text.chop(2);
        scale = factor;
        break;
    }

    QLocale locale;
    locale.setNumberOptions(QLocale::RejectGroupSeparator | QLocale::OmitGroupSeparator);
    bool ok = false;
    const double points = locale.toDouble(text.trimmed(), &ok) * scale;
    if (ok && points >= 0.01 && points <= 1296) return {points, {}};

    const QString minimum = locale.toString(0.01, 'f', 2);
    const QString maximum = locale.toString(1296);
    if (!ok || !std::isfinite(points)) {
        const QString invalid = QCoreApplication::translate(
            "TypeFields", "Saisie numérique incorrecte. Un nombre compris entre %1 pt et %2 pt est requis. La dernière valeur valide a été rétablie.");
        return {std::nullopt, invalid.arg(minimum, maximum)};
    }
    const QString range = QCoreApplication::translate(
        "TypeFields", "Une valeur comprise entre %1 pt et %2 pt est requise. La valeur la plus proche a été insérée.");
    return {std::clamp(points, 0.01, 1296.0), range.arg(minimum, maximum)};
}

void SizeEntry::warn(QWidget* parent) const
{
    if (warning.isEmpty()) return;
    QMessageBox box(QMessageBox::Warning, QStringLiteral("Imagine"), warning, QMessageBox::Ok, parent);
    box.setObjectName(QStringLiteral("typeSizeWarning"));
    box.exec();
}

namespace {

// La liste ouverte reçoit elle-même les touches. Échap doit aussi rendre le clavier à la vue dans ce cas.
class FamilyEscape final : public QObject {
public:
    FamilyEscape(QFontComboBox* box, std::function<void()> restore) : QObject(box), box_(box), restore_(std::move(restore))
    {
        box->installEventFilter(this);
        box->lineEdit()->installEventFilter(this);
        box->view()->installEventFilter(this);
        box->view()->window()->installEventFilter(this);
    }

    bool eventFilter(QObject*, QEvent* e) override
    {
        if (e->type() != QEvent::ShortcutOverride && e->type() != QEvent::KeyPress) return false;
        const auto* key = static_cast<QKeyEvent*>(e);
        // La touche Tab parcourt les champs de la barre au lieu de masquer les panneaux.
        if (e->type() == QEvent::ShortcutOverride && (key->key() == Qt::Key_Tab || key->key() == Qt::Key_Backtab)) {
            e->accept();
            return true;
        }
        if (key->key() != Qt::Key_Escape) return false;
        e->accept();
        if (e->type() == QEvent::KeyPress) {
            box_->hidePopup();
            restore_();
            box_->clearFocus();
        }
        return true;
    }

private:
    QFontComboBox* box_;
    std::function<void()> restore_;
};

} // namespace

void cancelFamilyOnEscape(QFontComboBox* box, std::function<void()> restore)
{
    new FamilyEscape(box, std::move(restore));
}

} // namespace TypeFields
