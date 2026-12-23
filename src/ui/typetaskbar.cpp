#include "typetaskbar.h"

#include "colorpicker.h"
#include "icons.h"
#include "textrender.h"
#include "toolstate.h"
#include "typefields.h"
#include "valuescrub.h"

#include <QAbstractItemView>
#include <QBoxLayout>
#include <QDoubleSpinBox>
#include <QFontDatabase>
#include <QFontComboBox>
#include <QKeyEvent>
#include <QLabel>
#include <QMenu>
#include <QMouseEvent>
#include <QSignalBlocker>
#include <QToolButton>

#include <algorithm>
#include <cmath>
#include <optional>
#include <utility>

namespace {

QToolButton* barButton(const char* icon, const QString& tip) { return ContextTaskBar::iconButton(icon, tip); }
QFrame* divider() { return ContextTaskBar::divider(); }

} // namespace

namespace {

// Le corps : tout nombre se tape, 0 et les trop grands compris ; hors de 0,01 à 1 296 pt, la borne la plus proche le remplace
class SizeSpin final : public QDoubleSpinBox {
public:
    explicit SizeSpin(const TypeFields::Units* units) : units_(units) {}
    mutable bool outside = false;

protected:
    QValidator::State validate(QString& text, int& pos) const override
    {
        const QValidator::State s = QDoubleSpinBox::validate(text, pos);
        return s != QValidator::Acceptable && typed(text) ? QValidator::Acceptable : s;
    }
    double valueFromText(const QString& text) const override
    {
        const auto v = typed(text);
        if (!v) return QDoubleSpinBox::valueFromText(text);
        const double points = *v / units_->scale(), kept = std::clamp(points, 0.01, 1296.0);
        outside = kept != points;
        return kept * units_->scale();
    }
    // Entrée valide le corps et s'arrête là : laissée au parent, elle ajouterait une ligne au texte en saisie
    void keyPressEvent(QKeyEvent* e) override
    {
        QDoubleSpinBox::keyPressEvent(e);
        if (e->key() == Qt::Key_Return || e->key() == Qt::Key_Enter) e->accept();
    }

private:
    const TypeFields::Units* units_;
    std::optional<double> typed(QString text) const
    {
        const QString unit = suffix().trimmed();
        text = text.trimmed();
        if (!unit.isEmpty() && text.endsWith(unit)) text = text.chopped(unit.size()).trimmed();
        bool ok = false;
        const double v = locale().toDouble(text, &ok);
        return ok && std::isfinite(v) ? std::optional(v) : std::nullopt;
    }
};

} // namespace

TypeTaskBar::TypeTaskBar(ToolState* tools, QAction* dynamic, QWidget* parent) : ContextTaskBar(QStringLiteral("typeTaskBar"), parent), tools_(tools)
{
    QHBoxLayout* l = body();

    // 2. La famille de polices
    family_ = new QFontComboBox;
    family_->setObjectName(QStringLiteral("typeTaskBarFamily"));
    family_->setToolTip(tr("Définir la famille de polices"));
    family_->setFixedWidth(180);
    family_->view()->setMinimumWidth(300);
    l->addWidget(family_);
    TypeFields::watchFamily(family_, [this] {
        family_->clearFocus();
        refresh();
    }, [this](const QString& family) { emit familyHovered(family); });
    connect(family_, &QFontComboBox::activated, this, [this](int index) {
        if (syncing_ || index < 0) return;
        tools_->setTextFamily(family_->itemText(index));
        emit changed();
    });

    // 3. Le corps, en points
    auto* size = new SizeSpin(&tools_->textUnits);
    size_ = size;
    size_->setObjectName(QStringLiteral("typeTaskBarSize"));
    size_->setToolTip(tr("Définir le corps de la police"));
    size_->setRange(0, 1296); // 0,01 à 1 296 dans Photoshop ; 0 : des corps différents, le champ est vide
    size_->setSpecialValueText(QStringLiteral(" "));
    size_->setButtonSymbols(QAbstractSpinBox::NoButtons);
    size_->setKeyboardTracking(false);
    size_->setSizePolicy(QSizePolicy::Fixed, QSizePolicy::Fixed);
    l->addWidget(size_);
    connect(size_, &QDoubleSpinBox::valueChanged, this, [this](double v) {
        if (syncing_) return;
        // Des corps différents : Échap pendant un glissement les rend tous (PhotoCraft)
        if (!sizesHeld_ && ValueScrub::current() && tools_->mixedText(img::CharPatch::Size)) {
            sizesHeld_ = true;
            emit sizesHeld(false);
            connect(ValueScrub::current(), &ValueScrub::finished, this, [this] { sizesHeld_ = false; }, Qt::SingleShotConnection);
        }
        if (v <= 0) { // champ vide
            if (std::exchange(sizesHeld_, false)) emit sizesHeld(true);
            return;
        }
        tools_->setTextSize(v / tools_->textUnits.scale());
        emit changed();
    });
    // Hors des bornes : la plus proche est posée, puis l'alerte le dit, une fois (PhotoCraft #25606)
    connect(size_, &QDoubleSpinBox::editingFinished, this, [this, size] {
        if (std::exchange(size->outside, false)) tools_->textUnits.outOfRange().warn(window());
    });
    l->addWidget(divider());

    // 4. La couleur du texte
    color_ = new QToolButton;
    color_->setObjectName(QStringLiteral("typeTaskBarColor"));
    color_->setToolTip(tr("Définir la couleur du texte"));
    color_->setFixedSize(26, 22);
    l->addWidget(color_);
    connect(color_, &QToolButton::clicked, this, [this] {
        const QColor c = ColorPickerDialog::getColor(tools_->textColor(), window(), tr("Sélecteur de couleurs (couleur du texte)"), true);
        if (!c.isValid()) return;
        tools_->setTextColor(c);
        refresh();
        emit changed();
    });
    l->addWidget(divider());

    // 5. Les trois alignements
    const char* alignIcons[3] = {"text-align-start", "text-align-center", "text-align-end"};
    for (int i = 0; i < 3; ++i) {
        align_[i] = barButton(alignIcons[i], QString());
        align_[i]->setObjectName(QStringLiteral("typeTaskBarAlign%1").arg(i));
        align_[i]->setCheckable(true);
        connect(align_[i], &QToolButton::clicked, this, [this, i] {
            tools_->setTextAlign(i);
            refresh();
            emit changed();
        });
        l->addWidget(align_[i]);
    }
    l->addWidget(divider());

    // 6. Texte dynamique
    QToolButton* fit = barButton("type-dynamic", QString());
    fit->setObjectName(QStringLiteral("typeTaskBarDynamic"));
    fit->setDefaultAction(dynamic);
    l->addWidget(fit);
    l->addWidget(divider());

    // 7. Créer un texte déformé
    QToolButton* warp = barButton("spline", tr("Créer un texte déformé"));
    warp->setObjectName(QStringLiteral("typeTaskBarWarp"));
    connect(warp, &QToolButton::clicked, this, &TypeTaskBar::warpRequested);
    l->addWidget(warp);

    // 8. Le menu ⋯ : Plus de propriétés d'abord, qui montre le panneau sans jamais le fermer (PhotoCraft #25606)
    auto* properties = new QAction(tr("Plus de propriétés"), this);
    connect(properties, &QAction::triggered, this, &TypeTaskBar::propertiesRequested);
    addMore({}, {properties});

    adjustSize();
    refresh();
}

void TypeTaskBar::refresh()
{
    const img::TextContent& t = tools_->text;
    syncing_ = true;
    const QString family = t.family.empty() ? defaultFontFamily() : QString::fromStdString(t.family);
    if (!family_->hasFocus()) {
        if (family_->currentFont().family() != family) family_->setCurrentFont(QFont(family));
        if (const QString shown = tools_->mixedText(img::CharPatch::Family) ? QString() : family; family_->currentText() != shown) family_->setEditText(shown);
    }
    const auto& units = tools_->textUnits;
    const bool changedUnit = size_->suffix() != units.suffix();
    if (changedUnit) {
        size_->setDecimals(units.kind == 0 ? 2 : 4);
        size_->setSuffix(units.suffix());
        size_->setMinimumWidth(units.kind == 0 ? 78 : 102);
    }
    size_->setMaximum(1296 * units.scale());
    const double size = tools_->mixedText(img::CharPatch::Size) ? 0 : t.size * units.scale();
    size_->setProperty("scrubStart", size > 0 ? QVariant() : QVariant(t.size * units.scale())); // champ vide : partir du premier corps
    if ((changedUnit || !size_->hasFocus()) && std::abs(size_->value() - size) > 1e-5) size_->setValue(size);
    const QColor c = QColor::fromRgbF(t.color[0], t.color[1], t.color[2]);
    const QString sheet = QStringLiteral("QToolButton { background: %1; border: 1px solid #222; border-radius: 2px; }").arg(c.name());
    if (color_->styleSheet() != sheet) color_->setStyleSheet(sheet);
    color_->setText(tools_->mixedText(img::CharPatch::Color) ? QStringLiteral("?") : QString()); // couleurs différentes
    // Texte vertical : en haut, au centre, en bas
    const bool vertical = t.vertical || tools_->tool == Tool::VerticalType || tools_->tool == Tool::VerticalTypeMask;
    const QString tips[3] = {vertical ? tr("Aligner le texte en haut") : tr("Aligner le texte à gauche"), tr("Centrer le texte"),
                             vertical ? tr("Aligner le texte en bas") : tr("Aligner le texte à droite")};
    for (int i = 0; i < 3; ++i) {
        align_[i]->setChecked(tools_->textAlign() == i);
        if (align_[i]->toolTip() != tips[i]) {
            align_[i]->setToolTip(tips[i]);
            const char* name = i == 0 ? "text-align-start" : i == 1 ? "text-align-center" : "text-align-end";
            const QPixmap px = icons::get(QLatin1String(name)).pixmap(18, 18);
            align_[i]->setIcon(vertical ? QIcon(px.transformed(QTransform().rotate(90))) : icons::get(QLatin1String(name)));
        }
    }
    syncing_ = false;
}
