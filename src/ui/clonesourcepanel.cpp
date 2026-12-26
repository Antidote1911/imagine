#include "clonesourcepanel.h"

#include "icons.h"
#include "preferences.h"
#include "session.h"
#include "toolstate.h"

#include <QCheckBox>
#include <QComboBox>
#include <QDoubleSpinBox>
#include <QGridLayout>
#include <QHBoxLayout>
#include <QLabel>
#include <QSpinBox>
#include <QToolButton>
#include <QVBoxLayout>

#include <algorithm>
#include <cmath>
#include <optional>

namespace {

QToolButton* toolButton(const char* icon, const QString& tip, bool checkable)
{
    auto* b = new QToolButton;
    b->setIcon(icons::get(QLatin1String(icon)));
    b->setToolTip(tip);
    b->setCheckable(checkable);
    b->setAutoRaise(true);
    return b;
}

// X et Y : la valeur est en pixels ; une longueur se tape avec son unité, que le champ garde ensuite (PhotoCraft #27599)
class OffsetField : public QDoubleSpinBox {
public:
    explicit OffsetField(const std::function<double()>& resolution) : resolution_(resolution) { setDecimals(6); }
    QString textFromValue(double v) const override
    {
        const int digits = unit_ == 0 ? 0 : 3;
        QString text = locale().toString(v / scale(unit_), 'f', digits);
        while (digits && text.endsWith(QLatin1Char('0'))) text.chop(1);
        if (!text.isEmpty() && !text.back().isDigit()) text.chop(1);
        if (text == QLatin1String("-0")) text = QStringLiteral("0");
        return text + CropSettings::unitSuffix(unit_);
    }
    double valueFromText(const QString& text) const override
    {
        // Le texte montré, pas retapé : la valeur exacte, sans l'arrondi de l'affichage
        if (text == textFromValue(value())) return value();
        const auto read = parse(text);
        if (!read) return value();
        const auto [number, unit] = *read;
        unit_ = unit;
        return std::clamp(unit == 0 ? std::round(number) : number * scale(unit), minimum(), maximum());
    }
    QValidator::State validate(QString& text, int&) const override { return parse(text) ? QValidator::Acceptable : QValidator::Intermediate; }
    void stepBy(int steps) override { setValue(value() + steps * scale(unit_)); }

private:
    double scale(int unit) const { return Preferences::unitPixels(unit, 0, resolution_ ? resolution_() : 72); }
    std::optional<std::pair<double, int>> parse(const QString& text) const
    {
        QString t = text.trimmed().toLower();
        int unit = unit_;
        if (t.endsWith(QLatin1String("po"))) t = t.chopped(2) + QLatin1String("in");
        for (int u = 0; u < 6; ++u)
            if (const QString suffix = CropSettings::unitSuffix(u).trimmed(); t.endsWith(suffix)) {
                unit = u;
                t.chop(suffix.size());
                break;
            }
        bool ok = false;
        const double v = t.trimmed().replace(QLatin1Char(','), QLatin1Char('.')).toDouble(&ok);
        if (!ok || !std::isfinite(v)) return std::nullopt;
        return std::pair(v, unit);
    }
    const std::function<double()>& resolution_;
    mutable int unit_ = 0;
};

// L et H : de 1 à 400 % ; une valeur tapée au-delà va au bout le plus proche au lieu d'être refusée touche par touche (PhotoCraft #27601)
class ScaleField : public QDoubleSpinBox {
public:
    explicit ScaleField(const char* name)
    {
        setRange(1, 400);
        setDecimals(1);
        setSuffix(QStringLiteral(" %"));
        setObjectName(QLatin1String(name));
        setKeyboardTracking(false);
        setFixedWidth(92);
    }
    double valueFromText(const QString& text) const override { return std::clamp(std::round(parse(text).value_or(value()) * 10) / 10, minimum(), maximum()); }
    QValidator::State validate(QString& text, int&) const override { return parse(text) ? QValidator::Acceptable : QValidator::Intermediate; }

private:
    static std::optional<double> parse(const QString& text)
    {
        QString t = text.trimmed();
        if (t.endsWith(QLatin1Char('%'))) t.chop(1);
        bool ok = false;
        const double v = t.trimmed().replace(QLatin1Char(','), QLatin1Char('.')).toDouble(&ok);
        return ok && std::isfinite(v) ? std::optional(v) : std::nullopt;
    }
};

QDoubleSpinBox* field(double min, double max, int decimals, const QString& suffix, const char* name)
{
    auto* f = new QDoubleSpinBox;
    f->setRange(min, max);
    f->setDecimals(decimals);
    f->setSuffix(suffix);
    f->setObjectName(QLatin1String(name));
    f->setKeyboardTracking(false);
    f->setFixedWidth(92);
    return f;
}

} // namespace

CloneSourcePanel::CloneSourcePanel(ToolState* tools, QWidget* parent) : QWidget(parent), tools_(tools)
{
    setObjectName(QStringLiteral("cloneSourcePanel"));
    auto* v = new QVBoxLayout(this);
    v->setContentsMargins(8, 8, 8, 8);
    v->setSpacing(6);

    // Les cinq sources
    auto* row = new QHBoxLayout;
    row->setSpacing(2);
    for (size_t i = 0; i < buttons_.size(); ++i) {
        QToolButton* b = buttons_[i] = toolButton("stamp", tr("Source de duplication"), true);
        b->setObjectName(QStringLiteral("cloneSource%1").arg(i + 1));
        b->setIconSize(QSize(20, 20));
        row->addWidget(b);
        connect(b, &QToolButton::clicked, this, [this, i] {
            tools_->clone.active = static_cast<int>(i);
            refresh();
            emit changed();
        });
    }
    row->addStretch();
    v->addLayout(row);
    sourceName_ = new QLabel;
    sourceName_->setObjectName(QStringLiteral("cloneSourceName"));
    sourceName_->setWordWrap(true);
    v->addWidget(sourceName_);

    // Décalage, taille, angle, symétries
    auto* grid = new QGridLayout;
    grid->setHorizontalSpacing(6);
    grid->setVerticalSpacing(4);
    grid->addWidget(new QLabel(tr("Décalage :")), 0, 0, 1, 2);
    flipH_ = toolButton("flip-vertical-2", tr("Retourner horizontalement"), true);
    flipH_->setObjectName(QStringLiteral("cloneFlipH"));
    flipV_ = toolButton("flip-horizontal-2", tr("Retourner verticalement"), true);
    flipV_->setObjectName(QStringLiteral("cloneFlipV"));
    auto* flips = new QHBoxLayout;
    flips->addStretch();
    flips->addWidget(flipH_);
    flips->addWidget(flipV_);
    grid->addLayout(flips, 0, 2, 1, 3);
    x_ = new OffsetField(resolution);
    y_ = new OffsetField(resolution);
    x_->setObjectName(QStringLiteral("cloneOffsetX"));
    y_->setObjectName(QStringLiteral("cloneOffsetY"));
    for (QDoubleSpinBox* f : {x_, y_}) {
        f->setRange(-300000, 300000);
        f->setKeyboardTracking(false);
        f->setFixedWidth(92);
    }
    width_ = new ScaleField("cloneWidth");
    height_ = new ScaleField("cloneHeight");
    angle_ = field(-360, 360, 1, QStringLiteral("°"), "cloneAngle");
    angle_->setWrapping(true);
    grid->addWidget(new QLabel(tr("X :")), 1, 0);
    grid->addWidget(x_, 1, 1);
    grid->addWidget(new QLabel(tr("L :")), 1, 2);
    grid->addWidget(width_, 1, 3);
    grid->addWidget(new QLabel(tr("Y :")), 2, 0);
    grid->addWidget(y_, 2, 1);
    grid->addWidget(new QLabel(tr("H :")), 2, 2);
    grid->addWidget(height_, 2, 3);
    link_ = toolButton("link", tr("Conserver les proportions"), true);
    link_->setObjectName(QStringLiteral("cloneLink"));
    grid->addWidget(link_, 1, 4, 2, 1);
    auto* angleIcon = new QLabel;
    angleIcon->setPixmap(icons::get(QStringLiteral("rotate-ccw")).pixmap(16, 16));
    angleIcon->setToolTip(tr("Rotation de la source de duplication"));
    grid->addWidget(angleIcon, 3, 2, Qt::AlignRight);
    grid->addWidget(angle_, 3, 3);
    reset_ = toolButton("undo-2", tr("Réinitialiser la transformation"), false);
    reset_->setObjectName(QStringLiteral("cloneReset"));
    grid->addWidget(reset_, 3, 4);
    grid->setColumnStretch(5, 1);
    v->addLayout(grid);

    // Vidéo : pas encore faite
    auto* frame = new QHBoxLayout;
    auto* frameLabel = new QLabel(tr("Décalage d'image :"));
    auto* frameOffset = new QSpinBox;
    frameOffset->setRange(-9999, 9999);
    frameLabel->setEnabled(false);
    frameOffset->setEnabled(false);
    frame->addWidget(frameLabel);
    frame->addWidget(frameOffset);
    frame->addStretch();
    v->addLayout(frame);
    auto* lockFrame = new QCheckBox(tr("Verrouiller l'image"));
    lockFrame->setEnabled(false);
    v->addWidget(lockFrame);

    // Incrustation
    auto* overlay = new QGridLayout;
    overlay->setHorizontalSpacing(12);
    show_ = new QCheckBox(tr("Afficher l'incrustation"));
    show_->setObjectName(QStringLiteral("cloneOverlayShow"));
    clipped_ = new QCheckBox(tr("Ecrêté"));
    clipped_->setObjectName(QStringLiteral("cloneOverlayClipped"));
    autoHide_ = new QCheckBox(tr("Masquer automatiquement"));
    autoHide_->setObjectName(QStringLiteral("cloneOverlayAutoHide"));
    invert_ = new QCheckBox(tr("Inverser"));
    invert_->setObjectName(QStringLiteral("cloneOverlayInvert"));
    opacity_ = new QSpinBox;
    opacity_->setRange(0, 100);
    opacity_->setSuffix(QStringLiteral(" %"));
    opacity_->setObjectName(QStringLiteral("cloneOverlayOpacity"));
    blend_ = new QComboBox;
    blend_->addItems({tr("Normal"), tr("Obscurcir"), tr("Eclaircir"), tr("Différence")});
    blend_->setObjectName(QStringLiteral("cloneOverlayBlend"));
    auto* opacityRow = new QHBoxLayout;
    opacityRow->addWidget(new QLabel(tr("Opacité :")));
    opacityRow->addWidget(opacity_);
    opacityRow->addStretch();
    overlay->addWidget(show_, 0, 0);
    overlay->addWidget(clipped_, 0, 1);
    overlay->addLayout(opacityRow, 1, 0);
    overlay->addWidget(autoHide_, 1, 1);
    overlay->addWidget(blend_, 2, 0, Qt::AlignLeft);
    overlay->addWidget(invert_, 2, 1);
    overlay->setColumnStretch(2, 1);
    v->addLayout(overlay);
    v->addStretch();

    for (QDoubleSpinBox* f : {x_, y_, width_, height_, angle_}) connect(f, &QDoubleSpinBox::valueChanged, this, &CloneSourcePanel::apply);
    // L et H liés : l'autre prend la même valeur, et lier donne à H celle de L (PhotoCraft #27606)
    const auto follow = [this](QDoubleSpinBox* other, double value) {
        if (syncing_ || !link_->isChecked()) return;
        syncing_ = true;
        other->setValue(value);
        syncing_ = false;
        apply();
    };
    connect(width_, &QDoubleSpinBox::valueChanged, this, [this, follow](double w) { follow(height_, w); });
    connect(height_, &QDoubleSpinBox::valueChanged, this, [this, follow](double h) { follow(width_, h); });
    connect(link_, &QToolButton::toggled, this, [this, follow] { follow(height_, width_->value()); });
    for (QToolButton* b : {link_, flipH_, flipV_}) connect(b, &QToolButton::toggled, this, &CloneSourcePanel::apply);
    for (QCheckBox* c : {show_, clipped_, autoHide_, invert_}) connect(c, &QCheckBox::toggled, this, &CloneSourcePanel::apply);
    connect(opacity_, &QSpinBox::valueChanged, this, &CloneSourcePanel::apply);
    connect(blend_, &QComboBox::currentIndexChanged, this, &CloneSourcePanel::apply);
    connect(reset_, &QToolButton::clicked, this, [this] {
        CloneSlot& s = tools_->clone.slot();
        s.width = s.height = 100;
        s.rotation = 0;
        s.flipH = s.flipV = false;
        refresh();
        emit changed();
    });
    refresh();
}

void CloneSourcePanel::refresh()
{
    syncing_ = true;
    const CloneSettings& c = tools_->clone;
    const CloneSlot& s = c.slot();
    for (size_t i = 0; i < buttons_.size(); ++i) {
        buttons_[i]->setChecked(static_cast<int>(i) == c.active);
        const CloneSlot& slot = c.sources[i];
        buttons_[i]->setToolTip(slot.source ? tr("Source de duplication : %1 : %2").arg(slot.document, slot.layer) : tr("Source de duplication"));
    }
    if (!s.source)
        sourceName_->clear(); // seulement où est la source, sans rien dire quand il n'y en a pas (PhotoCraft #27621)
    else if (!s.owner)
        sourceName_->setText(tr("Document fermé"));
    else if (const auto* owner = qobject_cast<const Session*>(s.owner.data()); owner && owner->doc().layerCount() == 1)
        sourceName_->setText(s.document);
    else
        sourceName_->setText(tr("%1 : %2").arg(s.document, s.layer));
    // Le décalage est celui du dernier trait (source − destination, comme dans PhotoCraft), 0 px sans source ; une saisie n'y
    // change alors rien (#27599)
    const QPointF off = s.offset ? -*s.offset : QPointF();
    x_->setValue(off.x());
    y_->setValue(off.y());
    width_->setValue(s.width);
    height_->setValue(s.height);
    angle_->setValue(s.rotation);
    link_->setChecked(s.linked);
    flipH_->setChecked(s.flipH);
    flipV_->setChecked(s.flipV);
    show_->setChecked(c.overlay.show);
    opacity_->setValue(c.overlay.opacity);
    clipped_->setChecked(c.overlay.clipped);
    autoHide_->setChecked(c.overlay.autoHide);
    invert_->setChecked(c.overlay.invert);
    blend_->setCurrentIndex(c.overlay.blend);
    syncing_ = false;
}

void CloneSourcePanel::apply()
{
    if (syncing_) return;
    CloneSettings& c = tools_->clone;
    CloneSlot& s = c.slot();
    if (s.source && s.offset) s.offset = QPointF(-x_->value(), -y_->value());
    s.width = width_->value();
    s.height = height_->value();
    s.rotation = angle_->value();
    s.linked = link_->isChecked();
    s.flipH = flipH_->isChecked();
    s.flipV = flipV_->isChecked();
    c.overlay.show = show_->isChecked();
    c.overlay.opacity = opacity_->value();
    c.overlay.clipped = clipped_->isChecked();
    c.overlay.autoHide = autoHide_->isChecked();
    c.overlay.invert = invert_->isChecked();
    c.overlay.blend = blend_->currentIndex();
    if (!s.source || !s.offset) refresh();
    emit changed();
}
