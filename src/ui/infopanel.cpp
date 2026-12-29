#include "infopanel.h"

#include "icons.h"
#include "preferences.h"

#include "core/adjust.h"
#include "core/color.h"
#include "core/document.h"

#include <QAccessible>
#include <QMenu>
#include <QFrame>
#include <QGridLayout>
#include <QLabel>
#include <QLocale>
#include <QScrollArea>
#include <QSettings>
#include <QToolButton>
#include <QVBoxLayout>

#include <algorithm>
#include <array>
#include <cmath>

namespace {

const QString kDash = QStringLiteral("–");

// Le volet se dimensionne à l'ouverture. Prévoir la hauteur du texte une fois replié à la
// largeur du panneau, avec de la place pour l'aide même si l'outil courant n'en a pas.
class InfoScroll final : public QScrollArea {
public:
    QSize sizeHint() const override
    {
        if (!widget()) return QScrollArea::sizeHint();
        const int width = std::max(276, widget()->minimumSizeHint().width());
        return {width, std::max({340, widget()->sizeHint().height(), widget()->heightForWidth(width)})};
    }
};

QFrame* rule()
{
    auto* f = new QFrame;
    f->setFrameShape(QFrame::HLine);
    f->setEnabled(false);
    return f;
}

} // namespace

InfoPanel::InfoPanel(QWidget* parent) : QWidget(parent)
{
    // Les lignes d'état, les dix points et l'aide peuvent dépasser la hauteur du volet.
    auto* outer = new QVBoxLayout(this);
    outer->setContentsMargins(0, 0, 0, 0);
    auto* scroll = new InfoScroll;
    scroll->setFrameShape(QFrame::NoFrame);
    scroll->setWidgetResizable(true);
    auto* content = new QWidget;
    auto* v = new QVBoxLayout(content);
    scroll->setWidget(content);
    outer->addWidget(scroll);
    v->setContentsMargins(10, 8, 10, 8);
    v->setSpacing(6);
    // Deux moitiés : RVB à gauche, CMJN à droite ; puis X, Y à gauche, L, H à droite
    // Deux lectures sous le pointeur, chacune avec sa pipette : un clic choisit son mode (Photoshop : couleurs réelles
    // et CMJN par défaut), gardé dans les réglages
    auto* colors = new QHBoxLayout;
    colors->setSpacing(8);
    const QSettings settings;
    depth_ = std::clamp(settings.value(QStringLiteral("info/depth"), int(Bits8)).toInt(), 0, DepthCount - 1);
    for (int k = 0; k < 2; ++k) {
        modes_[k] = std::clamp(settings.value(QStringLiteral("info/readout%1").arg(k + 1), k == 0 ? int(Actual) : int(Cmyk)).toInt(), 0, ReadoutCount - 1);
        auto* column = new QWidget;
        auto* g = new QGridLayout(column);
        g->setContentsMargins(0, 0, 0, 0);
        g->setHorizontalSpacing(4);
        g->setVerticalSpacing(1);
        auto* pick = new QToolButton;
        pick->setObjectName(QStringLiteral("readout%1").arg(k + 1));
        pick->setIcon(icons::get(QStringLiteral("pipette")));
        pick->setIconSize({14, 14});
        pick->setAutoRaise(true);
        pick->setToolTip(tr("Mode de la lecture"));
        connect(pick, &QToolButton::clicked, this, [this, pick, k] {
            QMenu menu;
            for (int m = 0; m < ReadoutCount; ++m) {
                QAction* a = menu.addAction(readoutName(m), this, [this, k, m] { setReadoutMode(k, m); });
                a->setCheckable(true);
                a->setChecked(m == modes_[k]);
                if (m == Proof || m == Rgb || m == Lab) menu.addSeparator();
            }
            addDepths(menu);
            menu.exec(pick->mapToGlobal(QPoint(0, pick->height())));
        });
        g->addWidget(pick, 0, 0, Qt::AlignTop);
        readouts_[k] = g;
        colors->addWidget(column, 1);
    }
    v->addLayout(colors);
    fillReadouts();
    v->addWidget(rule());
    // Mesure de la Règle : A (angle), D ou D1 et D2 (distances), au-dessus de la position
    measure_ = new QWidget;
    {
        auto* mv = new QVBoxLayout(measure_);
        mv->setContentsMargins(0, 0, 0, 0);
        auto* g = new QGridLayout;
        g->setHorizontalSpacing(8);
        g->setVerticalSpacing(1);
        angle_ = cell(g, 0, 0, tr("A :"));
        angle_->setObjectName(QStringLiteral("infoAngle"));
        length1_ = cell(g, 0, 2, tr("D :"));
        length1_->setObjectName(QStringLiteral("infoLength"));
        length1Name_ = qobject_cast<QLabel*>(g->itemAtPosition(0, 2)->widget());
        length2_ = cell(g, 1, 2, tr("D2 :"));
        length2_->setObjectName(QStringLiteral("infoLength2"));
        length2Name_ = qobject_cast<QLabel*>(g->itemAtPosition(1, 2)->widget());
        g->setColumnStretch(1, 1);
        g->setColumnStretch(3, 1);
        mv->addLayout(g);
        mv->addWidget(rule());
    }
    measure_->hide();
    v->addWidget(measure_);
    auto* where = new QGridLayout;
    where->setHorizontalSpacing(8);
    where->setVerticalSpacing(1);
    auto* units = new QToolButton;
    units->setObjectName(QStringLiteral("infoRulerUnits"));
    units->setAutoRaise(true);
    units->setIcon(icons::get(QStringLiteral("ruler")));
    units->setIconSize({14, 14});
    units->setToolTip(tr("Unités des règles"));
    connect(units, &QToolButton::clicked, this, [this, units] {
        emit rulerUnitsRequested(units->mapToGlobal(QPoint(0, units->height())));
    });
    where->addWidget(units, 0, 0, 2, 1, Qt::AlignTop);
    x_ = cell(where, 0, 1, tr("X :"));
    yPos_ = cell(where, 1, 1, tr("Y :"));
    x_->setObjectName(QStringLiteral("infoX"));
    yPos_->setObjectName(QStringLiteral("infoY"));
    w_ = cell(where, 0, 3, tr("L :"));
    h_ = cell(where, 1, 3, tr("H :"));
    w_->setObjectName(QStringLiteral("infoWidth"));
    h_->setObjectName(QStringLiteral("infoHeight"));
    where->setColumnStretch(2, 1);
    where->setColumnStretch(4, 1);
    v->addLayout(where);
    v->addWidget(rule());
    doc_ = new QLabel;
    doc_->setObjectName(QStringLiteral("infoDocumentSizes"));
    v->addWidget(doc_);
    color_ = new QLabel;
    color_->setObjectName(QStringLiteral("infoColor"));
    color_->setWordWrap(true);
    color_->hide();
    v->addWidget(color_);
    status_ = new QLabel;
    status_->setObjectName(QStringLiteral("infoStatus"));
    status_->setWordWrap(true);
    status_->setTextFormat(Qt::PlainText);
    status_->hide();
    v->addWidget(status_);
    samplers_ = new QWidget;
    auto* sv = new QVBoxLayout(samplers_);
    sv->setContentsMargins(0, 0, 0, 0);
    sv->addWidget(rule());
    samplerGrid_ = new QGridLayout;
    samplerGrid_->setHorizontalSpacing(8);
    samplerGrid_->setVerticalSpacing(1);
    sv->addLayout(samplerGrid_);
    samplers_->hide();
    v->addWidget(samplers_);
    hintRule_ = rule();
    hintRule_->hide();
    v->addWidget(hintRule_);
    colorHint_ = new QLabel(tr("Cliquez sur l’image pour choisir une nouvelle couleur"));
    colorHint_->setObjectName(QStringLiteral("infoColorHint"));
    colorHint_->setWordWrap(true);
    colorHint_->hide();
    v->addWidget(colorHint_);
    toolHint_ = new QLabel;
    toolHint_->setObjectName(QStringLiteral("infoToolHint"));
    toolHint_->setWordWrap(true);
    toolHint_->setTextFormat(Qt::PlainText);
    toolHint_->hide();
    v->addWidget(toolHint_);
    v->addStretch();
    setPointer({});
    setAreaSize({});
    setDocumentSizes({});
}

void InfoPanel::showColorHint(bool visible)
{
    colorHint_->setVisible(visible);
    toolHint_->setVisible(!visible && !toolHint_->text().isEmpty());
    hintRule_->setVisible(visible || !toolHint_->text().isEmpty());
}

void InfoPanel::setToolHint(const QString& text)
{
    if (toolHint_->text() == text) return;
    toolHint_->setText(text);
    showColorHint(!colorHint_->isHidden());
#if QT_VERSION >= QT_VERSION_CHECK(6, 8, 0) && QT_CONFIG(accessibility)
    if (toolHint_->isVisible() && QAccessible::isActive()) {
        QAccessibleAnnouncementEvent message(toolHint_, text);
        QAccessible::updateAccessibility(&message);
    }
#endif
}

void InfoPanel::setStatusRows(bool sizes, bool profile, const QStringList& extra)
{
    doc_->setVisible(sizes);
    color_->setVisible(profile && !color_->text().isEmpty());
    status_->setText(extra.join(QLatin1Char('\n')));
    status_->setVisible(!extra.isEmpty());
}

QLabel* InfoPanel::cell(QGridLayout* g, int row, int col, const QString& name)
{
    g->addWidget(new QLabel(name), row, col);
    auto* value = new QLabel(kDash);
    value->setMinimumWidth(40);
    g->addWidget(value, row, col + 1);
    return value;
}

std::array<int, 4> InfoPanel::cmyk(const QColor& c)
{
    const auto inks = img::rgbToCmyk({c.redF(), c.greenF(), c.blueF()}, img::workingCmyk());
    std::array<int, 4> out;
    for (size_t i = 0; i < 4; ++i) out[i] = static_cast<int>(std::lround(std::clamp(inks[i], 0.f, 1.f) * 100));
    return out;
}

QString InfoPanel::megabytes(qint64 bytes)
{
    if (bytes <= 0) return tr("0 octet"); // comme la barre d'état (PhotoCraft #29181)
    const double mb = static_cast<double>(bytes) / (1024.0 * 1024.0);
    if (mb >= 1) return QLocale().toString(mb, 'f', 2) + tr(" Mo");
    return QLocale().toString(static_cast<double>(bytes) / 1024.0, 'f', 1) + tr(" Ko");
}

void InfoPanel::setReadoutMode(int k, int mode)
{
    if (k < 0 || k > 1 || mode < 0 || mode >= ReadoutCount) return;
    modes_[k] = mode;
    QSettings().setValue(QStringLiteral("info/readout%1").arg(k + 1), mode);
    fillReadouts();
}

QString InfoPanel::depthName(int depth)
{
    return depth == Bits16 ? tr("16 bits") : depth == Bits32 ? tr("32 bits") : tr("8 bits");
}

void InfoPanel::setDepth(int depth)
{
    depth_ = std::clamp(depth, 0, DepthCount - 1);
    QSettings().setValue(QStringLiteral("info/depth"), depth_);
    fillReadouts();
}

void InfoPanel::addDepths(QMenu& menu)
{
    menu.addSeparator();
    for (int d = 0; d < DepthCount; ++d) {
        QAction* a = menu.addAction(depthName(d), this, [this, d] { setDepth(d); });
        a->setCheckable(true);
        a->setChecked(d == depth_);
    }
}

// « sRGB IEC61966-2.1 (RVB/8 bits) », comme la barre d'état de Photoshop
void InfoPanel::setDocumentColor(const img::DocumentColor* color)
{
    const bool indexed = color && color->format.mode == img::ColorMode::Indexed && color->table;
    if (std::exchange(indexed_, indexed) != indexed) fillReadouts();
    if (!color) return color_->clear();
    const auto name = [](img::ColorMode m) {
        switch (m) {
        case img::ColorMode::Bitmap: return tr("Bitmap");
        case img::ColorMode::Grayscale: return tr("Gris");
        case img::ColorMode::Indexed: return tr("Index");
        case img::ColorMode::Cmyk: return tr("CMJN");
        case img::ColorMode::Lab: return tr("Lab");
        case img::ColorMode::Multichannel: return tr("Multicouche");
        case img::ColorMode::Duotone: return tr("Bichromie");
        default: return tr("RVB");
        }
    };
    const int bits = color->format.mode == img::ColorMode::Bitmap ? 1 : 8 * img::sampleBytes(color->format.sample);
    const QString profile = color->profile ? QString::fromStdString(color->profile->description()) : tr("Sans profil");
    color_->setText(tr("%1 (%2/%3 bits)").arg(profile, name(color->format.mode), QString::number(bits)));
}

// Les noms et les valeurs des deux lectures dans leur mode, puis l'échelle dessous
void InfoPanel::fillReadouts()
{
    for (int k = 0; k < 2; ++k) {
        QGridLayout* g = readouts_[k];
        if (!g) continue;
        for (int i = g->count() - 1; i >= 0; --i) {
            QLayoutItem* item = g->itemAt(i);
            if (item->widget() && !qobject_cast<QToolButton*>(item->widget())) {
                QWidget* w = item->widget();
                g->removeWidget(w);
                w->hide();
                w->deleteLater();
            }
        }
        auto values = readout(pointer_, modes_[k], depth_);
        // Mode Masque : la couche seule, en noir (0 masqué, 255 sélectionné ; PhotoCraft #17797) ; un autre mode choisi reste
        if (const bool masked = quickMask_ && k == 0 && (modes_[k] == Actual || modes_[k] == Rgb); masked) {
            const auto shown = [this](float v) {
                if (depth_ == Bits32) return QString::number(v, 'f', 4);
                return QString::number(std::lround(std::clamp(v, 0.f, 1.f) * (depth_ == Bits16 ? 32768 : 255)));
            };
            values = {{tr("N :"), mask_ ? shown(*mask_) : kDash}};
        } else if (indexed_ && k == 0) values.emplace_back(tr("Idx :"), entry_ ? QString::number(*entry_) : kDash); // PhotoCraft #17538
        int row = 0;
        for (const auto& [name, value] : values) {
            g->addWidget(new QLabel(name), row, 1);
            auto* l = new QLabel(value);
            l->setMinimumWidth(40);
            g->addWidget(l, row, 2);
            ++row;
        }
        g->addWidget(new QLabel(depthName(depth_)), row, 1, 1, 2);
        g->setColumnStretch(2, 1);
    }
}

void InfoPanel::setQuickMask(bool on)
{
    if (quickMask_ == on) return;
    quickMask_ = on;
    mask_.reset();
    fillReadouts();
}

void InfoPanel::setPointer(const Sample& s)
{
    if (s.color || pointer_ || s.mask || s.quickMask != quickMask_) {
        quickMask_ = s.quickMask;
        mask_ = s.mask;
        pointer_ = s.color;
        entry_ = s.entry;
        fillReadouts();
    }
    if (measured_ && measured_->point) return; // X et Y montrent la règle
    if (s.guide) {
        x_->setText(s.guide->first ? positionText(s.guide->second, true) : kDash);
        yPos_->setText(s.guide->first ? kDash : positionText(s.guide->second, false));
    } else if (s.position) {
        x_->setText(positionText(s.position->x(), true));
        yPos_->setText(positionText(s.position->y(), false));
    } else {
        x_->setText(kDash);
        yPos_->setText(kDash);
    }
}

void InfoPanel::setUnit(int unit, QSizeF document, double dpi, QPointF zero)
{
    zero_ = zero;
    unit_ = unit;
    document_ = document;
    dpi_ = dpi;
}

// X ou Y, depuis le point zéro des règles (PhotoCraft #2955)
QString InfoPanel::positionText(double px, bool across) const
{
    const double zero = across ? zero_.x() : zero_.y();
    return lengthText((unit_ == 0 ? std::floor(px) : px) - zero, across ? document_.width() : document_.height());
}

QString InfoPanel::lengthText(double px, double extent) const
{
    if (unit_ == 0) return QString::number(std::llround(px));
    const double v = px / Preferences::unitPixels(unit_, extent, dpi_);
    // Positions et tailles : décimales fixes et signe de pourcentage (PhotoCraft #18003)
    return QString::number(v, 'f', Preferences::unitDecimals(unit_)) + (unit_ == 6 ? QStringLiteral("%") : QString());
}

void InfoPanel::setMeasure(const std::optional<Measure>& m)
{
    measured_ = m;
    measure_->setVisible(m.has_value());
    if (!m) return;
    // Angle à une décimale, distances à deux dans l'unité des règles (PhotoCraft)
    const auto length = [this](double px) {
        const double v = unit_ == 0 ? px : px / Preferences::unitPixels(unit_, document_.width(), dpi_);
        return QLocale().toString(v, 'f', 2);
    };
    // Un angle arrondi à zéro s'affiche « 0,0° », jamais « -0,0° » (PhotoCraft #24077)
    QString angle = QLocale().toString(m->angle, 'f', 1);
    if (angle == QLocale().toString(-0.0001, 'f', 1)) angle = QLocale().toString(0.0, 'f', 1);
    if (angle == QLocale().toString(-180.0, 'f', 1)) angle = QLocale().toString(180.0, 'f', 1);
    angle_->setText(angle + QStringLiteral("°"));
    const bool protractor = m->lengths.size() > 1;
    length1Name_->setText(protractor ? tr("D1 :") : tr("D :"));
    length1_->setText(m->lengths.empty() ? kDash : length(m->lengths[0]));
    length1_->setVisible(!m->lengths.empty());
    length1Name_->setVisible(!m->lengths.empty());
    length2_->setVisible(protractor);
    length2Name_->setVisible(protractor);
    if (protractor) length2_->setText(length(m->lengths[1]));
    if (m->point) {
        x_->setText(positionText(m->point->x(), true));
        yPos_->setText(positionText(m->point->y(), false));
    }
    if (m->size) {
        w_->setText(lengthText(m->size->width(), document_.width()));
        h_->setText(lengthText(m->size->height(), document_.height()));
    }
}

void InfoPanel::setAreaSize(std::optional<QSizeF> size)
{
    if (measured_ && measured_->size) return; // L et H montrent la règle
    w_->setText(size ? lengthText(size->width(), document_.width()) : kDash);
    h_->setText(size ? lengthText(size->height(), document_.height()) : kDash);
}

void InfoPanel::setDocumentSizes(std::optional<std::pair<qint64, qint64>> sizes)
{
    doc_->setText(sizes ? tr("Doc : %1/%2").arg(megabytes(sizes->first), megabytes(sizes->second)) : tr("Doc : %1").arg(kDash));
}

QString InfoPanel::readoutName(int mode)
{
    switch (mode) {
    case Actual: return tr("Couleurs réelles");
    case Proof: return tr("Couleurs d'épreuve");
    case Gray: return tr("Niveaux de gris");
    case Rgb: return tr("Couleurs RVB");
    case Web: return tr("Couleurs Web");
    case Hsb: return tr("Couleurs TSL");
    case Hsl: return tr("Couleurs TSI");
    case Cmyk: return tr("Couleurs CMJN");
    case Lab: return tr("Couleurs Lab");
    case TotalInk: return tr("Total d'encre");
    case Opacity: return tr("Opacité");
    default: return {};
    }
}

std::vector<std::pair<QString, QString>> InfoPanel::readout(const QColor& c, int mode)
{
    return readout(img::readoutOfRgb({c.redF(), c.greenF(), c.blueF()}, c.alphaF()), mode);
}

std::vector<std::pair<QString, QString>> InfoPanel::readout(const std::optional<img::Readout>& c, int mode, int depth)
{
    const auto num = [&](auto get) { return c ? get(*c) : kDash; };
    const auto real = [](double v) { return QString::number(v, 'f', 4); };
    // Une part de 0 à 1 : en pourcentage, sur 32768 ou telle quelle
    const auto part = [=](double v) {
        if (depth == Bits32) return real(v);
        v = std::clamp(v, 0.0, 1.0);
        return depth == Bits16 ? QString::number(std::lround(v * 32768)) : QStringLiteral("%1%").arg(std::lround(v * 100));
    };
    const auto pct = [](double v) { return QStringLiteral("%1%").arg(std::lround(std::clamp(v, 0.0, 1.0) * 100)); };
    if (mode == Actual && c) { // les couleurs du mode du document
        switch (c->format.mode) {
        case img::ColorMode::Cmyk: mode = Cmyk; break;
        case img::ColorMode::Lab: mode = Lab; break;
        case img::ColorMode::Bitmap:
        case img::ColorMode::Grayscale:
        case img::ColorMode::Duotone: mode = Gray; break;
        default: break;
        }
    }
    switch (mode) {
    case Gray:
        // Le gris de Photoshop : le pourcentage d'encre noire de la luminosité (0,3 R + 0,59 V + 0,11 B)
        return {{tr("N :"), num([&](const img::Readout& q) { return part(1.0 - static_cast<double>(q.gray)); })}};
    case Web: {
        const auto hex = [&](size_t i) {
            return num([i](const img::Readout& q) { return QStringLiteral("%1").arg(std::lround(q.rgb[i] * 255), 2, 16, QLatin1Char('0')).toUpper(); });
        };
        return {{tr("R :"), hex(0)}, {tr("V :"), hex(1)}, {tr("B :"), hex(2)}};
    }
    case Hsb: {
        const auto color = [](const img::Readout& q) { return QColor::fromRgbF(q.rgb[0], q.rgb[1], q.rgb[2]); };
        return {{tr("T :"), num([&](const img::Readout& q) { return QStringLiteral("%1°").arg(std::max(0, color(q).hsvHue())); })},
                {tr("S :"), num([&](const img::Readout& q) { return pct(color(q).hsvSaturationF()); })},
                {tr("L :"), num([&](const img::Readout& q) { return pct(color(q).valueF()); })}};
    }
    case Cmyk: {
        const auto ink = [&](size_t k) {
            return num([&, k](const img::Readout& q) { return part(q.cmyk[k]) + (q.printable ? QString() : QStringLiteral("!")); });
        };
        return {{tr("C :"), ink(0)}, {tr("M :"), ink(1)}, {tr("J :"), ink(2)}, {tr("N :"), ink(3)}};
    }
    case Lab: {
        const auto lab = [&](size_t k) {
            return num([&, k](const img::Readout& q) {
                if (depth == Bits32) return QString::number(q.lab[k], 'f', 2);
                const double v = depth == Bits16 ? (k == 0 ? q.lab[0] / 100.0 * 32768 : q.lab[k] * 256.0) : q.lab[k];
                return QString::number(std::lround(v));
            });
        };
        return {{tr("L :"), lab(0)}, {tr("a :"), lab(1)}, {tr("b :"), lab(2)}};
    }
    case TotalInk:
        return {{tr("TE :"), num([](const img::Readout& q) {
                     long sum = 0;
                     for (float v : q.cmyk) sum += std::lround(std::clamp(v, 0.f, 1.f) * 100);
                     return QStringLiteral("%1%").arg(sum);
                 })}};
    case Opacity: return {{tr("Op :"), num([&](const img::Readout& q) { return pct(q.alpha); })}};
    default: { // couleurs réelles, d'épreuve, RVB
        const auto rgb = [&](size_t i) {
            return num([&, i](const img::Readout& q) {
                if (depth == Bits32) return real(q.linear[i]);
                return QString::number(std::lround(q.rgb[i] * (depth == Bits16 ? 32768 : 255)));
            });
        };
        return {{tr("R :"), rgb(0)}, {tr("V :"), rgb(1)}, {tr("B :"), rgb(2)}};
    }
    }
}

const std::vector<int>& InfoPanel::samplerReadouts()
{
    static const std::vector<int> modes{Actual, Proof, Gray, Rgb, Web, Hsb, Hsl, Cmyk, Lab, TotalInk, Opacity};
    return modes;
}

bool InfoPanel::samplerMenuBreak(int mode) { return mode == Proof || mode == Lab; }

// Les valeurs d'un point, mesurées dans Photoshop par PhotoCraft (#11735) : l'échelle ne change que le RVB et le gris
std::vector<std::pair<QString, QString>> InfoPanel::samplerReadout(const std::optional<img::Readout>& c, int choice)
{
    int mode = choice % img::Document::kSamplerRange;
    const int range = choice / img::Document::kSamplerRange;
    if (mode == Actual && c) {
        switch (c->format.mode) {
        case img::ColorMode::Cmyk: mode = Cmyk; break;
        case img::ColorMode::Lab: mode = Lab; break;
        case img::ColorMode::Bitmap:
        case img::ColorMode::Grayscale:
        case img::ColorMode::Duotone: mode = Gray; break;
        default: break;
        }
    }
    if (mode == Proof) mode = Cmyk; // avec le format d'épreuve par défaut ; un autre n'a pas été mesuré
    const bool deep = c && c->format.sample == img::SampleType::F32;
    // Les valeurs codées ; un document 32 bits garde celles qui dépassent le blanc
    const auto coded = [&](size_t i) { return deep && img::linearLight(c->format) ? img::linearToSrgb(c->linear[i]) : c->rgb[i]; };
    const auto scaled = [range](float v) {
        if (range == Bits32) return QString::number(std::round(double{v} * 1000) / 1000 + 0.0, 'f', 3);
        return QString::number(std::lround(std::clamp(v, 0.f, 1.f) * (range == Bits16 ? 32768.f : 255.f)));
    };
    switch (mode) {
    case Actual:
    case Rgb: {
        // Un document RVB 32 bits montre sa lumière linéaire, la valeur codée prise au 1/32768 : 220 donne 182
        const bool linear = deep && c->format.mode == img::ColorMode::Rgb;
        const auto value = [&](size_t i) {
            if (!c) return kDash;
            return scaled(linear ? img::srgbToLinear(std::round(coded(i) * 32768.f) / 32768.f) : coded(i));
        };
        return {{tr("R :"), value(0)}, {tr("V :"), value(1)}, {tr("B :"), value(2)}};
    }
    case Gray: {
        if (!c) return {{tr("N :"), kDash}};
        const bool own = c->format.mode == img::ColorMode::Bitmap || c->format.mode == img::ColorMode::Grayscale || c->format.mode == img::ColorMode::Duotone;
        float gray = c->gray;
        if (range == Bits32 && deep) gray = own ? coded(0) : 0.3f * coded(0) + 0.59f * coded(1) + 0.11f * coded(2);
        if (c->format.sample == img::SampleType::U8) gray = std::round(gray * 255.f) / 255.f; // un de ses 256 niveaux
        // L'encre à l'échelle 8 bits, la valeur du gris aux autres
        return {{tr("N :"), range == Bits8 ? QStringLiteral("%1%").arg(std::lround(std::clamp(1.f - gray, 0.f, 1.f) * 100)) : scaled(gray)}};
    }
    case Hsl: {
        const auto part = [&](int k) {
            if (!c) return kDash;
            const auto [r, g, b] = c->rgb;
            const float top = std::max({r, g, b}), low = std::min({r, g, b}), light = (top + low) / 2, chroma = top - low;
            if (k == 0) return QStringLiteral("%1°").arg(std::max(0, QColor::fromRgbF(r, g, b).hsvHue()));
            const float sat = chroma <= 0 ? 0 : chroma / std::max(1 - std::abs(2 * light - 1), 1e-6f);
            return QStringLiteral("%1%").arg(std::lround(std::clamp(k == 1 ? sat : light, 0.f, 1.f) * 100));
        };
        return {{tr("T :"), part(0)}, {tr("S :"), part(1)}, {tr("I :"), part(2)}};
    }
    default: return readout(c, mode, Bits8);
    }
}

void InfoPanel::openSamplerMenu(int index, int choice, QPoint global)
{
    QMenu menu;
    const int mode = choice % img::Document::kSamplerRange, range = choice / img::Document::kSamplerRange;
    const auto add = [&](const QString& name, int to, bool on) {
        QAction* a = menu.addAction(name, this, [this, index, to] { emit samplerModeChanged(index, to); });
        a->setCheckable(true);
        a->setChecked(on);
    };
    for (const int m : samplerReadouts()) {
        add(readoutName(m), m + range * img::Document::kSamplerRange, m == mode);
        if (samplerMenuBreak(m)) menu.addSeparator();
    }
    menu.addSeparator();
    const QString ranges[DepthCount] = {tr("8 bits (0-255)"), tr("16 bits (0-32768)"), tr("32 bits (0,0-1,0)")};
    for (int r = 0; r < DepthCount; ++r) add(ranges[r], mode + r * img::Document::kSamplerRange, r == range);
    menu.addSeparator();
    menu.addAction(tr("Supprimer"), this, [this, index] { emit samplerDeleteRequested(index); });
    if (samplerChoice_ < 0) {
        menu.exec(global);
        return;
    }
    int k = 0; // tests : sans ouvrir le menu
    for (QAction* a : menu.actions())
        if (!a->isSeparator() && k++ == samplerChoice_) {
            samplerChoice_ = -1;
            a->trigger();
            return;
        }
}

void InfoPanel::setSamplers(const std::vector<std::optional<img::Readout>>& colors, const std::vector<int>& modes)
{
    // Les anciennes cases partent plus tard : le menu d'une d'elles peut être en cours
    while (QLayoutItem* item = samplerGrid_->takeAt(0)) {
        if (QWidget* w = item->widget()) {
            w->setObjectName(QString());
            w->hide();
            w->deleteLater();
        }
        delete item;
    }
    // Deux points par rangée, comme dans Photoshop : « #1 » au-dessus du bouton de son mode, et ses valeurs à côté. Le clic
    // droit sur « #n » ouvre le même menu
    constexpr int kRows = 5;
    for (size_t i = 0; i < colors.size(); ++i) {
        const int choice = i < modes.size() ? modes[i] : Actual, index = static_cast<int>(i);
        const int row = index / 2 * kRows, col = index % 2 * 3;
        if (index > 1 && index % 2 == 0) samplerGrid_->addWidget(rule(), row - 1, 0, 1, 6);
        auto* head = new QLabel(QStringLiteral("#%1").arg(i + 1));
        head->setObjectName(QStringLiteral("sampler%1").arg(i + 1));
        head->setContextMenuPolicy(Qt::CustomContextMenu);
        connect(head, &QWidget::customContextMenuRequested, this, [this, head, index, choice](QPoint pos) { openSamplerMenu(index, choice, head->mapToGlobal(pos)); });
        samplerGrid_->addWidget(head, row, col);
        auto* pick = new QToolButton;
        pick->setObjectName(QStringLiteral("samplerReadout%1").arg(i + 1));
        pick->setIcon(icons::get(QStringLiteral("pipette")));
        pick->setIconSize({14, 14});
        pick->setAutoRaise(true);
        pick->setToolTip(tr("Mode de la lecture"));
        pick->setAccessibleName(tr("Lecture du point #%1").arg(i + 1));
        pick->setAccessibleDescription(readoutName(choice % img::Document::kSamplerRange));
        connect(pick, &QToolButton::clicked, this, [this, pick, index, choice] { openSamplerMenu(index, choice, pick->mapToGlobal(QPoint(0, pick->height()))); });
        samplerGrid_->addWidget(pick, row + 1, col, 3, 1, Qt::AlignTop | Qt::AlignLeft);
        const auto values = samplerReadout(colors[i], choice);
        for (size_t k = 0; k < values.size(); ++k) {
            samplerGrid_->addWidget(new QLabel(values[k].first), row + static_cast<int>(k), col + 1);
            samplerGrid_->addWidget(new QLabel(values[k].second), row + static_cast<int>(k), col + 2);
        }
    }
    samplerGrid_->setColumnStretch(2, 1);
    samplerGrid_->setColumnStretch(5, 1);
    samplers_->setVisible(!colors.empty());
}

QString InfoPanel::text() const
{
    QStringList parts;
    for (const QLabel* l : findChildren<QLabel*>())
        if (!l->isHidden() || !l->testAttribute(Qt::WA_WState_ExplicitShowHide)) parts << l->text(); // pas les cases en attente de suppression
    return parts.join(QLatin1Char(' '));
}
