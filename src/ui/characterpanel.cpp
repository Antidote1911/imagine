#include "characterpanel.h"

#include "colorpicker.h"
#include "icons.h"
#include "toolstate.h"

#include <QComboBox>
#include <QDoubleSpinBox>
#include <QDoubleValidator>
#include <QFontComboBox>
#include <QFontDatabase>
#include <QGridLayout>
#include <QHBoxLayout>
#include <QLabel>
#include <QLineEdit>
#include <QLocale>
#include <QToolButton>
#include <QVBoxLayout>

#include <algorithm>
#include <cmath>

namespace {

using OT = img::TextContent::OpenType;
constexpr uint32_t kOpenTypeBits[8] = {OT::Liga, OT::Calt, OT::Dlig, OT::Swsh, OT::Salt, OT::Titl, OT::Ordn, OT::Frac};

QString number(double v)
{
    QString s = QLocale().toString(v, 'f', 2);
    while (s.contains(QLocale().decimalPoint()) && (s.endsWith(QLatin1Char('0')) || s.endsWith(QLocale().decimalPoint()))) s.chop(1);
    return s;
}

// Valeur d'une liste modifiable (« 12 pt », « 12,5 ») ; nan si le texte n'est pas un nombre
double valueOf(const QComboBox* c)
{
    QString t = c->currentText();
    t.remove(QStringLiteral("pt")).remove(QLatin1Char('%'));
    bool ok = false;
    const double v = QLocale().toDouble(t.trimmed(), &ok);
    if (ok) return v;
    const double w = t.trimmed().replace(QLatin1Char(','), QLatin1Char('.')).toDouble(&ok);
    return ok ? w : std::nan("");
}

// Liste modifiable avec ses valeurs proposées, comme celles de Photoshop
QComboBox* editable(const QString& tip, const QStringList& items, const char* icon)
{
    auto* c = new QComboBox;
    c->setEditable(true);
    c->addItems(items);
    c->setToolTip(tip);
    c->setInsertPolicy(QComboBox::NoInsert);
    if (icon) c->lineEdit()->addAction(icons::get(QLatin1String(icon)), QLineEdit::LeadingPosition);
    return c;
}

QDoubleSpinBox* spin(const QString& tip, double lo, double hi, const QString& suffix, const char* icon)
{
    auto* s = new QDoubleSpinBox;
    s->setRange(lo, hi);
    s->setDecimals(1);
    s->setSuffix(suffix);
    s->setToolTip(tip);
    s->setKeyboardTracking(false);
    (void)icon;
    return s;
}

} // namespace

CharacterPanel::CharacterPanel(ToolState* tools, QWidget* parent) : QWidget(parent), tools_(tools)
{
    setObjectName(QStringLiteral("characterPanel"));
    auto* root = new QVBoxLayout(this);
    root->setContentsMargins(8, 8, 8, 8);
    root->setSpacing(6);

    // Police et style
    auto* fontRow = new QHBoxLayout;
    family_ = new QFontComboBox;
    family_->setToolTip(tr("Définir la famille de polices"));
    style_ = new QComboBox;
    style_->setToolTip(tr("Définir le style de police"));
    fontRow->addWidget(family_, 3);
    fontRow->addWidget(style_, 2);
    root->addLayout(fontRow);

    auto* grid = new QGridLayout;
    grid->setHorizontalSpacing(8);
    grid->setVerticalSpacing(6);
    const QStringList sizes{QStringLiteral("6 pt"), QStringLiteral("8 pt"), QStringLiteral("9 pt"), QStringLiteral("10 pt"), QStringLiteral("11 pt"),
                            QStringLiteral("12 pt"), QStringLiteral("14 pt"), QStringLiteral("18 pt"), QStringLiteral("24 pt"), QStringLiteral("30 pt"),
                            QStringLiteral("36 pt"), QStringLiteral("48 pt"), QStringLiteral("60 pt"), QStringLiteral("72 pt")};
    size_ = editable(tr("Définir le corps de la police"), sizes, "type");
    QStringList leadings{tr("(Auto)")};
    leadings << sizes;
    leading_ = editable(tr("Définir l'interlignage"), leadings, nullptr);
    kerning_ = editable(tr("Définir le crénage entre deux caractères"), {tr("Métrique"), tr("Optique"), QStringLiteral("0")}, nullptr);
    kerning_->setEditable(false);
    tracking_ = editable(tr("Définir l'approche des caractères sélectionnés"),
                         {QStringLiteral("-100"), QStringLiteral("-75"), QStringLiteral("-50"), QStringLiteral("-25"), QStringLiteral("-10"), QStringLiteral("-5"),
                          QStringLiteral("0"), QStringLiteral("5"), QStringLiteral("10"), QStringLiteral("25"), QStringLiteral("50"), QStringLiteral("75"),
                          QStringLiteral("100"), QStringLiteral("200")},
                         nullptr);
    vscale_ = spin(tr("Mise à l'échelle verticale"), 0, 1000, QStringLiteral(" %"), nullptr);
    hscale_ = spin(tr("Mise à l'échelle horizontale"), 0, 1000, QStringLiteral(" %"), nullptr);
    shift_ = spin(tr("Définir le décalage vertical de la ligne de base"), -1000, 1000, QStringLiteral(" pt"), nullptr);
    color_ = new QToolButton;
    color_->setObjectName(QStringLiteral("characterColor"));
    color_->setToolTip(tr("Définir la couleur du texte"));
    color_->setFixedSize(44, 18);
    const auto label = [](const QString& text) {
        auto* l = new QLabel(text);
        l->setStyleSheet(QStringLiteral("color: #b4b4b4;"));
        return l;
    };
    grid->addWidget(size_, 0, 0);
    grid->addWidget(leading_, 0, 1);
    grid->addWidget(kerning_, 1, 0);
    grid->addWidget(tracking_, 1, 1);
    auto* vRow = new QHBoxLayout;
    vRow->addWidget(label(QStringLiteral("IT")));
    vRow->addWidget(vscale_, 1);
    auto* hRow = new QHBoxLayout;
    hRow->addWidget(label(QStringLiteral("T")));
    hRow->addWidget(hscale_, 1);
    grid->addLayout(vRow, 2, 0);
    grid->addLayout(hRow, 2, 1);
    auto* sRow = new QHBoxLayout;
    sRow->addWidget(label(QStringLiteral("Aª")));
    sRow->addWidget(shift_, 1);
    grid->addLayout(sRow, 3, 0);
    auto* cRow = new QHBoxLayout;
    cRow->addWidget(label(tr("Couleur :")));
    cRow->addWidget(color_);
    cRow->addStretch();
    grid->addLayout(cRow, 3, 1);
    root->addLayout(grid);

    // Boutons de style : Faux gras, Faux italique, Capitales, Petites capitales, Exposant, Indice, Souligné, Barré
    auto* styleRow = new QHBoxLayout;
    styleRow->setSpacing(2);
    const QString tips[8] = {tr("Faux gras"), tr("Faux italique"), tr("Capitales"), tr("Petites capitales"), tr("Exposant"), tr("Indice"), tr("Souligné"), tr("Barré")};
    const QString glyphs[8] = {QStringLiteral("T"), QStringLiteral("T"), QStringLiteral("TT"), QStringLiteral("Tт"), QStringLiteral("T¹"), QStringLiteral("T₁"),
                               QStringLiteral("T"), QStringLiteral("T")};
    for (int k = 0; k < 8; ++k) {
        auto* b = new QToolButton;
        b->setText(glyphs[k]);
        b->setToolTip(tips[k]);
        b->setCheckable(true);
        b->setAutoRaise(true);
        b->setFixedSize(26, 24);
        QFont f = b->font();
        f.setBold(k == 0);
        f.setItalic(k == 1);
        f.setUnderline(k == 6);
        f.setStrikeOut(k == 7);
        b->setFont(f);
        styles_[k] = b;
        styleRow->addWidget(b);
        connect(b, &QToolButton::toggled, this, [this, k](bool on) {
            if (syncing_ || !on) {
                if (!syncing_) read();
                return;
            }
            // Capitales et petites capitales, exposant et indice : l'un ou l'autre
            const int other = k == 2 ? 3 : k == 3 ? 2 : k == 4 ? 5 : k == 5 ? 4 : -1;
            if (other >= 0) {
                syncing_ = true;
                styles_[other]->setChecked(false);
                syncing_ = false;
            }
            read();
        });
    }
    styleRow->addStretch();
    root->addLayout(styleRow);
    // OpenType, dans l'ordre de Photoshop
    auto* openType = new QHBoxLayout;
    openType->setSpacing(2);
    const QString ot[8] = {QStringLiteral("fi"), QStringLiteral("ſt"), QStringLiteral("st"), QStringLiteral("A"), QStringLiteral("aᵈ"), QStringLiteral("T"),
                           QStringLiteral("1st"), QStringLiteral("½")};
    const QString otTips[8] = {tr("Ligatures standard"), tr("Variantes contextuelles"), tr("Ligatures conditionnelles"), tr("Lettres ornées"),
                               tr("Variantes stylistiques"), tr("Variantes de titrage"), tr("Ordinaux"), tr("Fractions")};
    for (int k = 0; k < 8; ++k) {
        auto* b = new QToolButton;
        b->setText(ot[k]);
        b->setToolTip(otTips[k]);
        b->setAutoRaise(true);
        b->setFixedSize(26, 24);
        b->setCheckable(true);
        openType_[k] = b;
        openType->addWidget(b);
        connect(b, &QToolButton::toggled, this, [this] { read(); });
    }
    openType->addStretch();
    root->addLayout(openType);
    // Langue (grisée) et lissage
    auto* bottom = new QHBoxLayout;
    auto* language = new QComboBox;
    language->addItem(tr("Français"));
    language->setToolTip(tr("Définir la langue des caractères sélectionnés pour la césure et l'orthographe"));
    language->setEnabled(false);
    antialias_ = new QComboBox;
    antialias_->addItems({tr("Sans"), tr("Net"), tr("Précis"), tr("Fort"), tr("Léger"), tr("Windows LCD"), tr("Windows")});
    antialias_->setToolTip(tr("Définir la méthode de lissage"));
    bottom->addWidget(language, 1);
    bottom->addWidget(antialias_, 1);
    root->addLayout(bottom);
    root->addStretch();

    connect(family_, &QFontComboBox::currentFontChanged, this, [this] {
        if (syncing_) return;
        fillStyles();
        read();
    });
    for (QComboBox* c : {style_, kerning_, antialias_}) connect(c, &QComboBox::activated, this, [this] { read(); });
    for (QComboBox* c : {size_, leading_, tracking_}) {
        connect(c, &QComboBox::activated, this, [this] { read(); });
        connect(c->lineEdit(), &QLineEdit::editingFinished, this, [this] { read(); });
    }
    for (QDoubleSpinBox* s : {vscale_, hscale_, shift_}) connect(s, &QDoubleSpinBox::valueChanged, this, [this] { read(); });
    connect(color_, &QToolButton::clicked, this, [this] {
        const img::TextContent& t = tools_->text;
        const QColor c = ColorPickerDialog::getColor(QColor::fromRgbF(t.color[0], t.color[1], t.color[2]), this, tr("Sélecteur de couleurs (couleur du texte)"));
        if (!c.isValid()) return;
        tools_->text.color = {static_cast<float>(c.redF()), static_cast<float>(c.greenF()), static_cast<float>(c.blueF())};
        refresh();
        emit changed();
    });
    refresh();
}

void CharacterPanel::fillStyles()
{
    const QSignalBlocker b(style_);
    style_->clear();
    style_->addItems(QFontDatabase::styles(family_->currentFont().family()));
    if (style_->count() == 0) style_->addItem(QStringLiteral("Regular"));
}

void CharacterPanel::refresh()
{
    syncing_ = true;
    const img::TextContent& t = tools_->text;
    const QString family = t.family.empty() ? QFontDatabase::systemFont(QFontDatabase::GeneralFont).family() : QString::fromStdString(t.family);
    if (family_->currentFont().family() != family) family_->setCurrentFont(QFont(family));
    fillStyles();
    if (!t.style.empty()) style_->setCurrentText(QString::fromStdString(t.style));
    size_->setEditText(number(t.size) + QStringLiteral(" pt"));
    leading_->setEditText(t.leading > 0 ? number(t.leading) + QStringLiteral(" pt") : tr("(Auto)"));
    kerning_->setCurrentIndex(int(t.kerning));
    tracking_->setEditText(QString::number(t.tracking));
    vscale_->setValue(t.vscale);
    hscale_->setValue(t.hscale);
    shift_->setValue(t.baselineShift);
    static constexpr uint8_t bits[8] = {img::TextContent::FauxBold,    img::TextContent::FauxItalic, img::TextContent::AllCaps,   img::TextContent::SmallCaps,
                                        img::TextContent::Superscript, img::TextContent::Subscript,  img::TextContent::Underline, img::TextContent::Strikethrough};
    for (int k = 0; k < 8; ++k) styles_[k]->setChecked(t.styles & bits[k]);
    for (int k = 0; k < 8; ++k) openType_[k]->setChecked(t.openType & kOpenTypeBits[k]);
    antialias_->setCurrentIndex(int(t.antialias));
    const QColor c = QColor::fromRgbF(t.color[0], t.color[1], t.color[2]);
    color_->setStyleSheet(QStringLiteral("QToolButton { background: %1; border: 1px solid #1e1e1e; }").arg(c.name()));
    syncing_ = false;
}

void CharacterPanel::read()
{
    if (syncing_) return;
    img::TextContent& t = tools_->text;
    t.family = family_->currentFont().family().toStdString();
    t.style = style_->currentText().toStdString();
    if (const double v = valueOf(size_); std::isfinite(v) && v > 0) t.size = static_cast<float>(std::min(v, 1296.0));
    const double lead = valueOf(leading_);
    t.leading = std::isfinite(lead) && lead > 0 ? static_cast<float>(std::min(lead, 5000.0)) : 0.f; // texte non numérique : (Auto)
    t.kerning = static_cast<img::TextContent::Kerning>(std::clamp(kerning_->currentIndex(), 0, 2));
    if (const double v = valueOf(tracking_); std::isfinite(v)) t.tracking = std::clamp(static_cast<int>(std::lround(v)), -1000, 10000);
    t.vscale = static_cast<float>(vscale_->value() > 0 ? vscale_->value() : 100);
    t.hscale = static_cast<float>(hscale_->value() > 0 ? hscale_->value() : 100);
    t.baselineShift = static_cast<float>(shift_->value());
    static constexpr uint8_t bits[8] = {img::TextContent::FauxBold,    img::TextContent::FauxItalic, img::TextContent::AllCaps,   img::TextContent::SmallCaps,
                                        img::TextContent::Superscript, img::TextContent::Subscript,  img::TextContent::Underline, img::TextContent::Strikethrough};
    t.styles = 0;
    for (int k = 0; k < 8; ++k)
        if (styles_[k]->isChecked()) t.styles |= bits[k];
    for (int k = 0; k < 8; ++k) t.openType = openType_[k]->isChecked() ? t.openType | kOpenTypeBits[k] : t.openType & ~kOpenTypeBits[k];
    t.antialias = static_cast<img::TextContent::AntiAlias>(std::clamp(antialias_->currentIndex(), 0, 6));
    refresh(); // les champs montrent les valeurs retenues (« 12 pt », « (Auto) »)
    emit changed();
}
