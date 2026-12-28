#include "typefields.h"
#include "textrender.h"
#include "toolstate.h"
#include "valuescrub.h"

#include <QAbstractItemView>
#include <QCoreApplication>
#include <QFontDatabase>
#include <QFontComboBox>
#include <QKeyEvent>
#include <QLineEdit>
#include <QLocale>
#include <QMessageBox>
#include <QMouseEvent>
#include <QScrollBar>

#include <algorithm>
#include <cmath>
#include <utility>

namespace TypeFields {

double Units::scale() const
{
    if (kind == 1) return std::max(1., dpi) / 72.;
    if (kind == 2) return 25.4 / 72.;
    return points / 72.; // le calque garde des points PostScript (PhotoCraft #26009)
}

QString Units::suffix() const
{
    if (kind == 1) return QStringLiteral(" px");
    if (kind == 2) return QStringLiteral(" mm");
    return QStringLiteral(" pt");
}

QString Units::format(double points) const
{
    QLocale locale;
    locale.setNumberOptions(QLocale::OmitGroupSeparator);
    const double v = points * scale();
    QString s = locale.toString(v, 'f', std::abs(v) < 0.01 ? 5 : 2);
    while (s.contains(locale.decimalPoint()) && (s.endsWith(QLatin1Char('0')) || s.endsWith(locale.decimalPoint()))) s.chop(1);
    return s + suffix();
}

void Units::choices(QComboBox* box, int first, double maximum) const
{
    const double factor = scale();
    if (box->property("typeScale").toDouble() == factor && box->property("typeUnit").toInt() == kind) return;
    const QSignalBlocker block(box);
    box->setProperty("typeScale", factor);
    box->setProperty("typeUnit", kind);
    ValueScrub::makeScrubbable(box, 0.01 * factor, maximum * factor);
    int index = first;
    // Des points ronds dans la taille choisie, comme on les taperait ; dans une autre unité, ceux du calque
    const double whole = kind == 0 ? factor : 1;
    for (int points : {6, 8, 9, 10, 11, 12, 14, 18, 24, 30, 36, 48, 60, 72}) {
        if (index >= box->count()) box->addItem(format(points / whole), points / whole);
        else {
            box->setItemText(index, format(points / whole));
            box->setItemData(index, points / whole);
        }
        ++index;
    }
}

std::optional<double> Units::readLength(const QComboBox* box) const
{
    // La liste garde la mesure exacte en points, même si le libellé en millimètres est arrondi.
    const int index = box->currentIndex();
    if (index >= 0 && box->currentText() == box->itemText(index) && box->currentData().isValid()) return box->currentData().toDouble();
    QString text = box->currentText().trimmed().toLower();
    double factor = 1. / scale();
    for (const auto& [unit, multiple] : {std::pair{"pt", 72.0 / points}, {"px", 72.0 / std::max(1.0, dpi)}, {"in", 72.0}, {"po", 72.0},
                                         {"cm", 72.0 / 2.54}, {"mm", 72.0 / 25.4}, {"pc", 12 * 72.0 / points}}) {
        if (!text.endsWith(QLatin1String(unit))) continue;
        text.chop(2);
        factor = multiple;
        break;
    }
    QLocale locale;
    locale.setNumberOptions(QLocale::RejectGroupSeparator | QLocale::OmitGroupSeparator);
    bool ok = false;
    const double length = locale.toDouble(text.trimmed(), &ok) * factor;
    if (!ok || !std::isfinite(length)) return std::nullopt;
    return length;
}

// Une borne affichée au centième rend la borne exacte : 0,01 et 1 300,86 pt traditionnels sont permis
double Units::atEnd(double length, double low, double high) const
{
    if (kind != 0 || points == 72) return length;
    for (const double end : {low, high})
        if (std::round(length * scale() * 100) == std::round(end * scale() * 100)) return end;
    return length;
}

SizeEntry Units::readSize(const QComboBox* box, bool cents) const
{
    auto points = readLength(box);
    if (points && cents && kind == 0) points = std::round(*points * scale() * 100) / 100 / scale();
    if (points) points = atEnd(*points, 0.01, 1296);
    if (points && *points >= 0.01 && *points <= 1296) return {points, {}};

    const QString minimum = format(0.01);
    const QString maximum = format(1296);
    if (!points) {
        const QString invalid = QCoreApplication::translate(
            "TypeFields", "Saisie numérique incorrecte. Un nombre compris entre %1 et %2 est requis. La dernière valeur valide a été rétablie.");
        return {std::nullopt, invalid.arg(minimum, maximum)};
    }
    return outOfRange(*points);
}

SizeEntry Units::outOfRange(double points, double low, double high) const
{
    return {std::clamp(points, low, high), rangeWarning(format(low), format(high))};
}

QString rangeWarning(const QString& low, const QString& high)
{
    return QCoreApplication::translate("TypeFields", "Une valeur comprise entre %1 et %2 est requise. La valeur la plus proche a été insérée.").arg(low, high);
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
class FamilyPicker final : public QObject {
public:
    FamilyPicker(QFontComboBox* box, std::function<void()> restore, std::function<void(const QString&)> preview)
        : QObject(box), box_(box), view_(box->view()), restore_(std::move(restore)), preview_(std::move(preview))
    {
        box->installEventFilter(this);
        box->lineEdit()->installEventFilter(this);
        view_->installEventFilter(this);
        view_->window()->installEventFilter(this);
        view_->viewport()->installEventFilter(this);
        view_->setMouseTracking(true);
        connect(view_->verticalScrollBar(), &QScrollBar::valueChanged, this, [this] {
            if (!hovered_.isEmpty()) follow(view_->viewport()->mapFromGlobal(QCursor::pos()));
        });
    }

    bool eventFilter(QObject* object, QEvent* e) override
    {
        if (e->type() == QEvent::Hide || (e->type() == QEvent::Leave && object == view_->viewport())) show({});
        if (e->type() == QEvent::MouseMove && object == view_->viewport()) follow(static_cast<QMouseEvent*>(e)->position().toPoint());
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
    void follow(QPoint point)
    {
        const QModelIndex index = view_->indexAt(point);
        show(index.isValid() && index.flags().testFlag(Qt::ItemIsEnabled) ? index.data().toString() : QString());
    }

    void show(const QString& family)
    {
        if (hovered_ == family) return;
        hovered_ = family;
        preview_(family);
    }

    QFontComboBox* box_;
    QAbstractItemView* view_;
    std::function<void()> restore_;
    std::function<void(const QString&)> preview_;
    QString hovered_;
};

} // namespace

bool missingFont(const ToolState& tools)
{
    const img::TextContent& t = tools.text;
    if (tools.textIsDefault || tools.mixedText(img::CharPatch::Family)) return false;
    const bool family = QFontDatabase::hasFamily(QString::fromStdString(t.family));
    // Une graisse choisie sur l'axe d'une police variable ne vient pas du style
    if (family && (tools.mixedText(img::CharPatch::FontStyle) || t.axis("wght"))) return false;
    return !missingTextFont(t).isEmpty();
}

QString familyText(const ToolState& tools, const QString& family)
{
    if (tools.mixedText(img::CharPatch::Family)) return {};
    return missingFont(tools) ? QLatin1Char('[') + family + QLatin1Char(']') : family;
}

void showMissingStyle(QComboBox* box, const ToolState& tools)
{
    const QSignalBlocker b(box);
    const QString style = QString::fromStdString(tools.text.style);
    box->clear();
    box->setPlaceholderText(tools.mixedText(img::CharPatch::FontStyle) ? QString() : QLatin1Char('[') + (style.isEmpty() ? QStringLiteral("Regular") : style) + QLatin1Char(']'));
}

void watchFamily(QFontComboBox* box, std::function<void()> restore, std::function<void(const QString&)> preview)
{
    new FamilyPicker(box, std::move(restore), std::move(preview));
}

} // namespace TypeFields
