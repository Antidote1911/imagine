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
#include <QFormLayout>
#include <QKeyEvent>
#include <QLabel>
#include <QMenu>
#include <QMouseEvent>
#include <QSignalBlocker>
#include <QToolButton>
#include <QWidgetAction>

#include <algorithm>
#include <cmath>
#include <optional>
#include <tuple>
#include <utility>

namespace {

QToolButton* barButton(const char* icon, const QString& tip) { return ContextTaskBar::iconButton(icon, tip); }
QFrame* divider() { return ContextTaskBar::divider(); }

} // namespace

namespace {

// Un nombre de la barre : tout nombre se tape ; hors des bornes, la plus proche le remplace. Le minimum du champ est à part :
// des valeurs différentes ou l'interlignage automatique, le champ est alors vide ou montre un mot
class BarSpin final : public QDoubleSpinBox {
public:
    BarSpin(double low, double high, const TypeFields::Units* units = nullptr) : low_(low), high_(high), units_(units)
    {
        setButtonSymbols(QAbstractSpinBox::NoButtons);
        setKeyboardTracking(false);
        setSizePolicy(QSizePolicy::Fixed, QSizePolicy::Fixed);
    }
    bool takesWords = false; // tout autre texte que des chiffres donne le minimum : (Auto)

    bool outside() const { return outside_; }
    // La borne qui a remplacé la saisie est posée : le dire, une fois
    void warnOutside(QWidget* parent)
    {
        if (!std::exchange(outside_, false)) return;
        const auto entry = units_ ? units_->outOfRange(low_, low_, high_)
                                  : TypeFields::SizeEntry{low_, TypeFields::rangeWarning(locale().toString(low_, 'f', 0), locale().toString(high_, 'f', 0))};
        entry.warn(parent);
    }

protected:
    QValidator::State validate(QString& text, int& pos) const override
    {
        if (takesWords) return QValidator::Acceptable;
        const QValidator::State s = QDoubleSpinBox::validate(text, pos);
        return s != QValidator::Acceptable && typed(text) ? QValidator::Acceptable : s;
    }
    double valueFromText(const QString& text) const override
    {
        const auto v = typed(text);
        if (!v) return takesWords ? minimum() : QDoubleSpinBox::valueFromText(text);
        const double scale = units_ ? units_->scale() : 1, value = units_ ? units_->atEnd(*v / scale, low_, high_) : *v, kept = std::clamp(value, low_, high_);
        outside_ = kept != value;
        return kept * scale;
    }
    // Entrée valide le nombre et s'arrête là : laissée au parent, elle ajouterait une ligne au texte en saisie
    void keyPressEvent(QKeyEvent* e) override
    {
        QDoubleSpinBox::keyPressEvent(e);
        if (e->key() == Qt::Key_Return || e->key() == Qt::Key_Enter) e->accept();
    }

private:
    double low_, high_;
    const TypeFields::Units* units_;
    mutable bool outside_ = false;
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
    family_ = new TypeFields::FamilyBox;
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
    static_cast<TypeFields::FamilyBox*>(family_)->facePicked = [this](const QString& family, const QString& style) {
        if (syncing_) return;
        tools_->setTextFamily(family);
        tools_->setTextStyle(style);
        emit changed();
    };

    // 3. Le corps, en points
    auto* size = new BarSpin(0.01, 1296, &tools_->textUnits);
    size_ = size;
    size_->setObjectName(QStringLiteral("typeTaskBarSize"));
    size_->setToolTip(tr("Définir le corps de la police"));
    size_->setRange(0, 1296); // 0,01 à 1 296 dans Photoshop ; 0 : des corps différents, le champ est vide
    size_->setSpecialValueText(QStringLiteral(" "));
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
    connect(size_, &QDoubleSpinBox::editingFinished, this, [this, size] { size->warnOutside(window()); });
    l->addWidget(divider());

    // 4. La couleur du texte
    color_ = new QToolButton;
    color_->setObjectName(QStringLiteral("typeTaskBarColor"));
    color_->setToolTip(tr("Définir la couleur du texte"));
    color_->setFixedSize(26, 22);
    l->addWidget(color_);
    connect(color_, &QToolButton::clicked, this, [this] {
        const QColor c = ColorPickerDialog::getColor(tools_->textColor(), window(), tr("Sélecteur de couleurs (couleur du texte)"),
            [this](const QColor& tried) { emit textColorTried(tried); }, ColorPickerDialog::Light::Free);
        emit textColorTried({});
        if (!c.isValid() || tools_->textMask) return; // un masque de texte n'a pas de couleur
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

    // 7. Plus d'options de texte : Interligne, Approche, Faux gras, Faux italique et Souligné
    addTextOptions();

    // 8. Le menu ⋯ : Plus de propriétés d'abord, qui montre le panneau sans jamais le fermer (PhotoCraft #25606)
    auto* properties = new QAction(tr("Plus de propriétés"), this);
    connect(properties, &QAction::triggered, this, &TypeTaskBar::propertiesRequested);
    addMore({}, {properties});

    adjustSize();
    refresh();
}

void TypeTaskBar::addTextOptions()
{
    options_ = barButton("sliders-horizontal", tr("Plus d'options de texte"));
    options_->setObjectName(QStringLiteral("typeTaskBarOptions"));
    options_->setPopupMode(QToolButton::InstantPopup);
    auto* menu = new QMenu(options_);
    menu->setObjectName(QStringLiteral("typeTaskBarOptionsPopup"));
    auto* content = new QWidget;
    auto* form = new QFormLayout(content);
    form->setContentsMargins(10, 8, 10, 8);

    auto* leading = new BarSpin(0.01, 5000, &tools_->textUnits);
    leading->takesWords = true;
    leading_ = leading;
    leading_->setObjectName(QStringLiteral("typeTaskBarLeading"));
    leading_->setMinimumWidth(90);
    form->addRow(tr("Interligne :"), leading_);
    auto* tracking = new BarSpin(-1000, 10000);
    tracking_ = tracking;
    tracking_->setObjectName(QStringLiteral("typeTaskBarTracking"));
    tracking_->setMinimumWidth(90);
    tracking_->setDecimals(0);
    tracking_->setRange(-1001, 10000); // -1001 : des approches différentes, le champ est vide
    tracking_->setSpecialValueText(QStringLiteral(" "));
    form->addRow(tr("Approche :"), tracking_);
    connect(leading_, &QDoubleSpinBox::valueChanged, this, [this](double v) {
        if (syncing_) return;
        tools_->text.leading = static_cast<float>(std::min(v / tools_->textUnits.scale(), 5000.0)); // 0 : (Auto)
        tools_->chooseText(img::CharPatch::Leading);
        emit changed();
    });
    connect(tracking_, &QDoubleSpinBox::valueChanged, this, [this](double v) {
        if (syncing_ || v < -1000) return;
        tools_->text.tracking = static_cast<int>(std::lround(v));
        tools_->chooseText(img::CharPatch::Tracking);
        emit changed();
    });
    // La borne est posée : la fenêtre des options se ferme et l'alerte le dit
    for (BarSpin* spin : {leading, tracking})
        connect(spin, &QDoubleSpinBox::editingFinished, this, [this, spin] { if (spin->outside()) options_->menu()->close(), spin->warnOutside(window()); });

    auto* row = new QHBoxLayout;
    row->setSpacing(4);
    const std::tuple<const char*, QString, uint8_t> toggles[3] = {{"typeTaskBarBold", tr("Faux gras"), img::CharStyle::FauxBold},
                                                                  {"typeTaskBarItalic", tr("Faux italique"), img::CharStyle::FauxItalic},
                                                                  {"typeTaskBarUnderline", tr("Souligné"), img::CharStyle::Underline}};
    for (int k = 0; k < 3; ++k) {
        const auto& [name, tip, bit] = toggles[k];
        auto* b = new QToolButton;
        b->setObjectName(QLatin1String(name));
        b->setText(QStringLiteral("T"));
        b->setToolTip(tip);
        b->setAccessibleName(tip);
        b->setCheckable(true);
        b->setAutoRaise(true);
        b->setFixedSize(28, 26);
        QFont f = b->font();
        f.setBold(k == 0);
        f.setItalic(k == 1);
        f.setUnderline(k == 2);
        b->setFont(f);
        connect(b, &QToolButton::clicked, this, [this, bit](bool on) {
            uint8_t& styles = tools_->text.styles;
            styles = static_cast<uint8_t>(on ? styles | bit : styles & ~bit);
            emit changed();
        });
        styles_[k] = b;
        row->addWidget(b);
    }
    row->addStretch();
    form->addRow(row);
    auto* action = new QWidgetAction(menu);
    action->setDefaultWidget(content);
    menu->addAction(action);
    options_->setMenu(menu);
    body()->addWidget(options_);
}

void TypeTaskBar::refresh(bool mask)
{
    const img::TextContent& t = tools_->text;
    syncing_ = true;
    const QString family = t.family.empty() ? defaultFontFamily() : QString::fromStdString(t.family);
    if (!family_->hasFocus()) {
        if (family_->currentFont().family() != family) family_->setCurrentFont(QFont(family));
        if (const QString shown = TypeFields::familyText(*tools_, family); family_->currentText() != shown) family_->setEditText(shown);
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
    const bool unknown = tools_->textMask || tools_->mixedText(img::CharPatch::Color); // « ? » noir sur blanc (PhotoCraft #19548, #12081)
    const QString sheet = QStringLiteral("QToolButton { background: %1; color: black; border: 1px solid #222; border-radius: 2px; }").arg(unknown ? QStringLiteral("#ffffff") : c.name());
    if (color_->styleSheet() != sheet) color_->setStyleSheet(sheet);
    color_->setText(unknown ? QStringLiteral("?") : QString()); // couleurs différentes
    color_->setEnabled(!mask); // un masque de texte fait une sélection, sans couleur (PhotoCraft)
    // Plus d'options de texte
    if (leading_->suffix() != units.suffix()) {
        leading_->setDecimals(units.kind == 0 ? 2 : 4);
        leading_->setSuffix(units.suffix());
    }
    leading_->setMaximum(5000 * units.scale());
    leading_->setSpecialValueText(tools_->mixedText(img::CharPatch::Leading) ? QStringLiteral(" ") : tr("(Auto)"));
    const double leading = tools_->mixedText(img::CharPatch::Leading) ? 0 : t.leading * units.scale();
    if (std::abs(leading_->value() - leading) > 1e-5) leading_->setValue(leading);
    const double tracking = tools_->mixedText(img::CharPatch::Tracking) ? -1001 : t.tracking;
    if (tracking_->value() != tracking) tracking_->setValue(tracking);
    constexpr uint8_t bits[3] = {img::CharStyle::FauxBold, img::CharStyle::FauxItalic, img::CharStyle::Underline};
    for (int k = 0; k < 3; ++k) styles_[k]->setChecked(t.styles & bits[k]);
    // Texte vertical : en haut, au centre, en bas
    const bool vertical = t.vertical || tools_->tool == Tool::VerticalType || tools_->tool == Tool::VerticalTypeMask;
    const QString tips[3] = {vertical ? tr("Aligner le texte en haut") : tr("Aligner le texte à gauche"), tr("Centrer le texte"),
                             vertical ? tr("Aligner le texte en bas") : tr("Aligner le texte à droite")};
    for (int i = 0; i < 3; ++i) {
        align_[i]->setChecked(tools_->textAlign() == i);
        // « Centrer le texte » se dit pareil dans les deux sens : l'icône a son propre témoin
        if (align_[i]->toolTip() != tips[i] || align_[i]->property("vertical").toBool() != vertical) {
            align_[i]->setToolTip(tips[i]);
            align_[i]->setProperty("vertical", vertical);
            const char* name = i == 0 ? "text-align-start" : i == 1 ? "text-align-center" : "text-align-end";
            const QPixmap px = icons::get(QLatin1String(name)).pixmap(18, 18);
            align_[i]->setIcon(vertical ? QIcon(px.transformed(QTransform().rotate(90))) : icons::get(QLatin1String(name)));
        }
    }
    syncing_ = false;
}
