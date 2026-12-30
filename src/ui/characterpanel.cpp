#include "characterpanel.h"
#include "valuescrub.h"
#include "typefields.h"

#include "colormenu.h"
#include "colorpicker.h"
#include "icons.h"
#include "toolstate.h"
#include "textrender.h"

#include <QAbstractItemView>
#include <QCollator>
#include <QComboBox>
#include <QDoubleSpinBox>
#include <QStandardItemModel>
#include <QFontComboBox>
#include <QFontDatabase>
#include <QFontInfo>
#include <QGuiApplication>
#if QT_VERSION >= QT_VERSION_CHECK(6, 9, 0)
#include <QFontVariableAxis>
#endif
#include <QGridLayout>
#include <QContextMenuEvent>
#include <QHBoxLayout>
#include <QHash>
#include <QMenu>
#include <QLabel>
#include <QLineEdit>
#include <QLocale>
#include <QSettings>
#include <QSlider>
#include <QTimer>
#include <QToolButton>
#include <QVBoxLayout>

#include <algorithm>
#include <cmath>
#include <optional>

namespace {

using OT = img::TextContent::OpenType;
constexpr uint32_t kOpenTypeBits[8] = {OT::Liga, OT::Calt, OT::Dlig, OT::Swsh, OT::Salt, OT::Titl, OT::Ordn, OT::Frac};

// Crénage et approche. Les mesures typographiques sont lues par TypeFields::Units.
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
    auto* s = new TypeFields::LimitSpin;
    s->setRange(lo, hi);
    s->setDecimals(1);
    s->setSuffix(suffix);
    s->setToolTip(tip);
    s->setKeyboardTracking(false);
    (void)icon;
    return s;
}

} // namespace

CharacterPanel::CharacterPanel(ToolState* tools, QWidget* parent, bool properties) : QWidget(parent), tools_(tools)
{
    setObjectName(properties ? QStringLiteral("propertiesCharacter") : QStringLiteral("characterPanel"));
    auto* root = new QVBoxLayout(this);
    const int margin = properties ? 0 : 8;
    root->setContentsMargins(margin, margin, margin, margin);
    root->setSpacing(properties ? 2 : 6);

    // Police et style
    auto* fontRow = new QHBoxLayout;
    family_ = new TypeFields::FamilyBox;
    family_->setToolTip(tr("Définir la famille de polices"));
    TypeFields::watchFamily(family_, [this] { refresh(); }, [this](const QString& family) { emit familyHovered(family); });
    style_ = new QComboBox;
    style_->setToolTip(tr("Définir le style de police"));
    fontRow->addWidget(family_, 3);
    fontRow->addWidget(style_, 2);
    root->addLayout(fontRow);

    auto* grid = new QGridLayout;
    grid->setHorizontalSpacing(8);
    grid->setVerticalSpacing(properties ? 2 : 6);
    size_ = editable(tr("Définir le corps de la police"), {tr("Autre")}, "type");
    size_->setObjectName(QStringLiteral("characterSize"));
    size_->insertSeparator(1);
    static_cast<QStandardItemModel*>(size_->model())->item(0)->setEnabled(false);
    leading_ = editable(tr("Définir l'interlignage"), {tr("(Auto)")}, nullptr);
    leading_->setObjectName(QStringLiteral("characterLeading"));
    const QStringList spacing{QStringLiteral("-100"), QStringLiteral("-75"), QStringLiteral("-50"), QStringLiteral("-25"), QStringLiteral("-10"),
                              QStringLiteral("-5"), QStringLiteral("0"), QStringLiteral("5"), QStringLiteral("10"), QStringLiteral("25"),
                              QStringLiteral("50"), QStringLiteral("75"), QStringLiteral("100"), QStringLiteral("200")};
    kerning_ = editable(tr("Définir le crénage entre deux caractères"), {tr("Métrique"), tr("Optique")}, nullptr);
    kerning_->insertSeparator(kerning_->count());
    for (const QString& value : spacing) {
        const bool zero = value == QLatin1String("0");
        if (zero) kerning_->insertSeparator(kerning_->count());
        kerning_->addItem(value);
        if (zero) kerning_->insertSeparator(kerning_->count());
    }
    tracking_ = editable(tr("Définir l'approche des caractères sélectionnés"), spacing, nullptr);
    ValueScrub::makeScrubbable(tracking_, -1000, 10000);
    vscale_ = spin(tr("Mise à l'échelle verticale"), 0, 1000, QStringLiteral(" %"), nullptr);
    hscale_ = spin(tr("Mise à l'échelle horizontale"), 0, 1000, QStringLiteral(" %"), nullptr);
    vscale_->setObjectName(QStringLiteral("textVScale"));
    hscale_->setObjectName(QStringLiteral("textHScale"));
    shift_ = spin(tr("Définir le décalage vertical de la ligne de base"), -1296, 1296, tools_->textUnits.suffix(), nullptr);
    shift_->setObjectName(QStringLiteral("characterShift"));
    color_ = new QToolButton;
    color_->setObjectName(QStringLiteral("characterColor"));
    color_->setToolTip(tr("Définir la couleur du texte"));
    color_->setFixedSize(44, 18);
    const auto label = [](const QString& text) {
        auto* l = new QLabel(text);
        l->setStyleSheet(QStringLiteral("color: #b4b4b4;"));
        return l;
    };
    const auto measure = [&](QComboBox* box, int row, int col, const QString& glyph) {
        if (!properties || glyph.isEmpty()) {
            grid->addWidget(box, row, col);
            return;
        }
        auto* l = label(glyph);
        l->setBuddy(box);
        l->setToolTip(box->toolTip());
        auto* cell = new QHBoxLayout;
        cell->setSpacing(3);
        cell->addWidget(l);
        cell->addWidget(box, 1);
        grid->addLayout(cell, row, col);
    };
    measure(size_, 0, 0, {});
    measure(leading_, 0, 1, QStringLiteral("A↕"));
    measure(kerning_, 1, 0, QStringLiteral("AV"));
    measure(tracking_, 1, 1, QStringLiteral("A↔"));
    grid->setColumnStretch(0, 1);
    grid->setColumnStretch(1, 1);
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
    if (!properties) { // avec les fonctionnalités d'Asie orientale de Texte › Options de langue (PhotoCraft #32330)
        tsumeRow_ = new QWidget;
        auto* row = new QHBoxLayout(tsumeRow_);
        row->setContentsMargins(0, 0, 0, 0);
        auto* name = label(tr("Tsume :"));
        row->addWidget(name);
        tsume_ = spin(tr("Définir le tsume des caractères sélectionnés"), -1, 100, QStringLiteral(" %"), nullptr);
        tsume_->setDecimals(0);
        static_cast<TypeFields::LimitSpin*>(tsume_)->least = 0; // -1 : des valeurs différentes, le champ est vide
        tsume_->setSpecialValueText(QStringLiteral(" "));
        tsume_->setObjectName(QStringLiteral("characterTsume"));
        name->setBuddy(tsume_);
        row->addWidget(tsume_, 1);
        grid->addWidget(tsumeRow_, 4, 0);
    }
    root->addLayout(grid);
    axesBox_ = new QWidget;
    axesBox_->setObjectName(QStringLiteral("characterAxes"));
    axesGrid_ = new QGridLayout(axesBox_);
    axesGrid_->setContentsMargins(0, 0, 0, 0);
    axesGrid_->setVerticalSpacing(properties ? 2 : 4);
    axesGrid_->setColumnStretch(1, 1);
    axesBox_->hide();
    root->addWidget(axesBox_);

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
        b->setFixedSize(properties ? QSize(24, 21) : QSize(26, 24));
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
    openType->setSpacing(1);
    const QString ot[11] = {QStringLiteral("fi"), QStringLiteral("ſt"), QStringLiteral("st"), QStringLiteral("A"), QStringLiteral("aᵈ"), QStringLiteral("T"),
                           QStringLiteral("1st"), QStringLiteral("½"), QStringLiteral("↔"), QStringLiteral("カ"), QStringLiteral("I")};
    const QString otTips[8] = {tr("Ligatures standard"), tr("Variantes contextuelles"), tr("Ligatures conditionnelles"), tr("Lettres ornées"),
                               tr("Variantes stylistiques"), tr("Variantes de titrage"), tr("Ordinaux"), tr("Fractions")};
    for (int k = 0; k < 11; ++k) {
        auto* b = new QToolButton;
        b->setText(ot[k]);
        if (k == 10) {
            QFont f = b->font();
            f.setItalic(true);
            b->setFont(f);
        }
        b->setAutoRaise(true);
        b->setFixedSize(properties ? QSize(21, 21) : QSize(23, 24));
        b->setCheckable(true);
        openType_[k] = b;
        openType->addWidget(b);
        if (k < 8) {
            b->setToolTip(otTips[k]);
            connect(b, &QToolButton::toggled, this, [this] { read(); });
        } else b->setEnabled(false);
    }
    openType->addStretch();
    root->addLayout(openType);
    // Chiffres : ceux avec lesquels 0 à 9 sont dessinés (PhotoCraft #10996, #6685), dans l'ordre de PhotoCraft
    auto* digitRow = new QHBoxLayout;
    if (!properties) digitRow->addWidget(new QLabel(tr("Chiffres :")));
    digits_ = new QComboBox;
    digits_->setObjectName(QStringLiteral("characterDigits"));
    digits_->addItems({tr("Tels que tapés"), tr("Occidentaux"), tr("Contextuels"), tr("Dévanagari"), tr("Bengali"), tr("Gourmoukhi"), tr("Goudjarati"),
                       tr("Odia"), tr("Tamoul"), tr("Télougou"), tr("Kannada"), tr("Malayalam"), tr("Arabes-indiens"), tr("Persans")});
    digits_->setToolTip(tr("Définir les chiffres avec lesquels dessiner ceux du texte"));
    digitRow->addWidget(digits_, 1);
    root->addLayout(digitRow);
    // Langue (les 59 de PhotoCraft, par ordre alphabétique) et lissage
    language_ = new QComboBox;
    language_->setObjectName(QStringLiteral("characterLanguage"));
    {
        std::vector<std::pair<QString, QString>> list;
        for (const auto& [tag, name] : textLanguages()) list.emplace_back(name, QLatin1String(tag));
        QCollator order;
        order.setCaseSensitivity(Qt::CaseInsensitive);
        std::sort(list.begin(), list.end(), [&order](const auto& a, const auto& b) { return order.compare(a.first, b.first) < 0; });
        for (const auto& [name, tag] : list) language_->addItem(name, tag);
    }
    language_->setToolTip(tr("Définir la langue des caractères sélectionnés pour la césure et l'orthographe"));
    antialias_ = new QComboBox;
    antialias_->addItems({tr("Sans"), tr("Net"), tr("Précis"), tr("Fort"), tr("Léger"), tr("Windows LCD"), tr("Windows")});
    antialias_->setToolTip(tr("Définir la méthode de lissage"));
    if (properties) {
        // Dans Propriétés le lissage rejoint l'orientation dans Options de texte.
        antialias_->setParent(this);
        antialias_->setObjectName(QStringLiteral("propertiesAntialias"));
        digitRow->addWidget(language_, 1);
        for (auto* box : findChildren<QComboBox*>()) {
            box->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Fixed);
            box->setAccessibleName(box->toolTip());
        }
        for (auto* spin : {vscale_, hscale_, shift_}) spin->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Fixed);
        family_->view()->setMinimumWidth(280);
        language_->view()->setMinimumWidth(language_->view()->sizeHintForColumn(0) + 32);
    } else {
        auto* bottom = new QHBoxLayout;
        bottom->addWidget(language_, 1);
        bottom->addWidget(antialias_, 1);
        root->addLayout(bottom);
        root->addStretch();
    }

    // La frappe filtre les familles. Seul un choix validé change le texte.
    connect(family_, &QFontComboBox::activated, this, [this](int index) {
        if (syncing_ || index < 0) return;
        tools_->setTextFamily(family_->itemText(index));
        read();
    });
    static_cast<TypeFields::FamilyBox*>(family_)->facePicked = [this](const QString& family, const QString& style) {
        if (syncing_) return;
        tools_->setTextFamily(family);
        tools_->setTextStyle(style);
        read();
    };
    connect(style_, &QComboBox::activated, this, [this] {
        tools_->setTextStyle(style_->currentText());
        read();
    });
    connect(antialias_, &QComboBox::activated, this, [this] { read(); });
    connect(digits_, &QComboBox::activated, this, [this](int i) {
        if (syncing_) return;
        tools_->text.digits = static_cast<img::CharStyle::Digits>(i);
        tools_->chooseText(img::CharPatch::Digits);
        read();
    });
    connect(language_, &QComboBox::activated, this, [this] {
        if (syncing_) return;
        tools_->text.language = language_->currentData().toString().toStdString();
        tools_->chooseText(img::CharPatch::Language);
        read();
    });
    for (QComboBox* c : {size_, leading_, kerning_, tracking_}) {
        connect(c, &QComboBox::activated, this, [this] { read(); });
        connect(c->lineEdit(), &QLineEdit::editingFinished, this, [this] { read(); });
    }
    for (QDoubleSpinBox* s : {vscale_, hscale_, shift_}) connect(s, &QDoubleSpinBox::valueChanged, this, [this] { read(); });
    if (tsume_)
        connect(tsume_, &QDoubleSpinBox::valueChanged, this, [this](double v) {
            if (syncing_ || v < 0) return;
            tools_->text.tsume = static_cast<float>(v / 100);
            tools_->chooseText(img::CharPatch::Tsume);
            read();
        });
    connect(color_, &QToolButton::clicked, this, [this] {
        const QColor c = ColorPickerDialog::getColor(tools_->textColor(), this, tr("Sélecteur de couleurs (couleur du texte)"),
            [this](const QColor& tried) { emit textColorTried(tried); }, ColorPickerDialog::Light::Free);
        emit textColorTried({});
        if (!c.isValid() || tools_->textMask) return; // un masque de texte n'a pas de couleur
        tools_->setTextColor(c);
        refresh();
        emit changed();
    });
    refresh();
}

void CharacterPanel::setTarget(bool text, bool editing, bool vertical)
{
    const bool numbers = !text || editing;
    if (numbers != (!text_ || editing_)) {
        auto* model = static_cast<QStandardItemModel*>(kerning_->model());
        for (int i = 2; i < kerning_->count(); ++i)
            if (!kerning_->itemText(i).isEmpty()) model->item(i)->setEnabled(numbers);
    }
    text_ = text;
    editing_ = editing;
    vertical_ = vertical;
}

// Même cible que Texte › OpenType, y compris si seule une partie de la sélection est en japonais.
void CharacterPanel::bindJapaneseFeatures(QAction* metrics, QAction* kana, QAction* italics)
{
    int k = 8;
    for (QAction* action : {metrics, kana, italics}) {
        QToolButton* button = openType_[k++];
        const QString reason = action == metrics ? tr("La métrique proportionnelle est toujours activée.")
                                                 : tr("Nécessite du texte japonais dans une police qui prend en charge cette fonction.");
        const auto sync = [button, action, reason] {
            button->setAccessibleName(action->text());
            button->setToolTip(action->isEnabled() ? action->text() : action->text() + QLatin1Char('\n') + reason);
            button->setChecked(action->isChecked());
            button->setEnabled(action->isEnabled());
        };
        connect(action, &QAction::changed, button, sync);
        connect(button, &QToolButton::clicked, action, &QAction::trigger);
        sync();
    }
}

void CharacterPanel::fillMenu(QMenu& menu)
{
    const auto missing = [&menu](const QString& label, bool checked = false) { // rien ne les fait encore, ni dans PhotoCraft
        QAction* a = menu.addAction(label);
        a->setEnabled(false);
        a->setCheckable(checked);
        a->setChecked(checked);
    };
    const auto toggle = [this](QMenu& to, const QString& label, QToolButton* b) {
        QAction* a = to.addAction(label, this, [b] { b->toggle(); });
        a->setCheckable(true);
        a->setChecked(b->isChecked());
    };
    menu.addAction(tr("Changer l'orientation du texte"), this, &CharacterPanel::orientationRequested)->setEnabled(text_);
    {
        // Pour un texte vertical ou le style du prochain texte : coché tant que les caractères romains se tiennent droits, décoché
        // quand ils se couchent le long des colonnes (PhotoCraft #16375, #26783)
        QAction* a = menu.addAction(tr("Alignement vertical standard des caractères romains"), this, [this](bool on) {
            tools_->text.openType = on ? tools_->text.openType & ~uint32_t(img::CharStyle::RotateRoman) : tools_->text.openType | img::CharStyle::RotateRoman;
            emit changed();
        });
        a->setObjectName(QStringLiteral("rotateRoman"));
        a->setCheckable(true);
        a->setChecked(!tools_->text.hasFeature(img::CharStyle::RotateRoman));
        a->setEnabled(!text_ || vertical_);
    }
    missing(tr("Tate-chu-yoko"));
    menu.addSeparator();
    menu.addMenu(tr("Alignement des caractères"))->setEnabled(false);
    menu.addSeparator();
    auto* openType = new ColorMenu(tr("OpenType"), &menu); // ses lignes aussi peuvent être masquées et colorées
    menu.addMenu(openType);
    for (int k = 0; k < 8; ++k) toggle(*openType, openType_[k]->toolTip(), openType_[k]);
    for (int k = 8; k < 11; ++k) {
        QToolButton* b = openType_[k];
        QAction* a = openType->addAction(b->accessibleName(), b, &QToolButton::click);
        a->setCheckable(true);
        a->setChecked(b->isChecked());
        a->setEnabled(b->isEnabled());
    }
    for (int k = 0; k < 8; ++k) {
        if (k == 6) menu.addSeparator();
        toggle(menu, styles_[k]->toolTip(), styles_[k]);
    }
    menu.addSeparator();
    // Ce réglage vient du calque PSD, la commande reste en lecture seule.
    QAction* widths = menu.addAction(tr("Largeurs fractionnaires"));
    widths->setCheckable(true);
    widths->setChecked(tools_->text.fractionalWidths);
    widths->setEnabled(false);
    missing(tr("Disposition système"));
    menu.addSeparator();
    missing(tr("Sans coupure"));
    menu.addSeparator();
    menu.addMenu(tr("Fonctionnalités du Moyen-Orient"))->setEnabled(false);
    menu.addSeparator();
    menu.addAction(tr("Réinitialiser les caractères"), this, [this] {
        if (!text_) {
            tools_->resetNextCharacters();
            refresh();
            emit changed();
            return;
        }
        // Tous les réglages de départ ; le corps est celui de l'option de l'outil (PhotoCraft)
        const img::TextContent start = ToolState::startText();
        const std::string language = tools_->text.language; // la langue reste (PhotoCraft #17954)
        tools_->text.takeCharacter(start);
        tools_->text.size = tools_->textDefault.size;
        tools_->text.language = language;
        tools_->chooseText(img::CharPatch::all(start).fields & ~img::CharPatch::Language);
        tools_->resetText = true;
        refresh();
        emit changed();
    })->setEnabled((text_ || document_) && !editing_);
}

std::vector<std::pair<const char*, QString>> CharacterPanel::textLanguages()
{
    // Étiquettes BCP 47 et noms (PhotoCraft, type_tool/values.rs, #20244)
    return {{"ar", tr("Arabe")},
            {"bg", tr("Bulgare")},
            {"bn", tr("Bengali")},
            {"ca", tr("Catalan")},
            {"cs", tr("Tchèque")},
            {"da", tr("Danois")},
            {"de-DE", tr("Allemand")},
            {"de-1901", tr("Allemand (ancienne orthographe)")},
            {"de-CH", tr("Allemand (Suisse)")},
            {"de-CH-1901", tr("Allemand (Suisse, ancienne orthographe)")},
            {"el", tr("Grec")},
            {"en-US", tr("Anglais (États-Unis)")},
            {"en-GB", tr("Anglais (Royaume-Uni)")},
            {"en-CA", tr("Anglais (Canada)")},
            {"es", tr("Espagnol")},
            {"et", tr("Estonien")},
            {"fa", tr("Persan")},
            {"fi", tr("Finnois")},
            {"fr", tr("Français")},
            {"fr-CA", tr("Français (Canada)")},
            {"gu", tr("Gujarati")},
            {"he", tr("Hébreu")},
            {"hi", tr("Hindi")},
            {"hr", tr("Croate")},
            {"hu", tr("Hongrois")},
            {"id", tr("Indonésien")},
            {"is", tr("Islandais")},
            {"it", tr("Italien")},
            {"ja", tr("Japonais")},
            {"ka", tr("Géorgien")},
            {"kn", tr("Kannada")},
            {"ko", tr("Coréen")},
            {"lt", tr("Lituanien")},
            {"lv", tr("Letton")},
            {"ml", tr("Malayalam")},
            {"mr", tr("Marathi")},
            {"nb", tr("Norvégien (bokmål)")},
            {"nn", tr("Norvégien (nynorsk)")},
            {"nl", tr("Néerlandais")},
            {"or", tr("Odia")},
            {"pa", tr("Pendjabi")},
            {"pl", tr("Polonais")},
            {"pt-BR", tr("Portugais (Brésil)")},
            {"pt-PT", tr("Portugais (Portugal)")},
            {"ro", tr("Roumain")},
            {"ru", tr("Russe")},
            {"sk", tr("Slovaque")},
            {"sl", tr("Slovène")},
            {"sr", tr("Serbe")},
            {"sv", tr("Suédois")},
            {"ta", tr("Tamoul")},
            {"te", tr("Télougou")},
            {"th", tr("Thaï")},
            {"tr", tr("Turc")},
            {"uk", tr("Ukrainien")},
            {"ur", tr("Ourdou")},
            {"vi", tr("Vietnamien")},
            {"zh-Hans", tr("Chinois (simplifié)")},
            {"zh-Hant", tr("Chinois (traditionnel)")}};
}

void CharacterPanel::contextMenuEvent(QContextMenuEvent* e)
{
    QMenu menu(this);
    fillMenu(menu);
    menu.exec(e->globalPos());
}

void CharacterPanel::fillStyles()
{
    const QSignalBlocker b(style_);
    style_->clear();
    style_->setPlaceholderText({});
    style_->addItems(QFontDatabase::styles(family_->currentFont().family()));
    if (style_->count() == 0) style_->addItem(QStringLiteral("Regular"));
}

namespace {

struct FontAxis {
    std::string tag;
    QString name;
    double min = 0, start = 0, max = 0;
};

// Axes d'une police variable (Qt 6.9), avec la graisse de son style pour départ
std::vector<FontAxis> fontAxes(const QString& family, const QString& style)
{
    std::vector<FontAxis> out;
#if QT_VERSION >= QT_VERSION_CHECK(6, 9, 0)
    const QFont font = textAxisFont(family, style);
    const QList<QFontVariableAxis> axes = QFontInfo(font).variableAxes();
    for (const QFontVariableAxis& a : axes) {
        if (!(a.minimumValue() < a.maximumValue())) continue;
        const QByteArray tag = a.tag().toString();
        const QString name = tag == "wght"   ? CharacterPanel::tr("Graisse")
                             : tag == "wdth" ? CharacterPanel::tr("Largeur")
                             : tag == "opsz" ? CharacterPanel::tr("Corps optique")
                             : tag == "slnt" ? CharacterPanel::tr("Inclinaison")
                             : tag == "ital" ? CharacterPanel::tr("Italique")
                             : a.name().isEmpty() ? QString::fromLatin1(tag)
                                                  : a.name();
        const double start = font.isVariableAxisSet(a.tag()) ? font.variableAxisValue(a.tag()) : tag == "wght" ? double(font.weight()) : a.defaultValue();
        out.push_back({tag.toStdString(), name, a.minimumValue(), std::clamp(start, double(a.minimumValue()), double(a.maximumValue())), a.maximumValue()});
    }
    std::ranges::sort(out, [](const FontAxis& a, const FontAxis& b) {
        const auto rank = [](const std::string& t) { return t == "wght" ? 0 : t == "wdth" ? 1 : 2; };
        return std::pair(rank(a.tag), a.name) < std::pair(rank(b.tag), b.name);
    });
#else
    Q_UNUSED(family)
    Q_UNUSED(style)
#endif
    return out;
}

constexpr int kAxisSteps = 1000;

} // namespace

void CharacterPanel::refreshAxes()
{
    const img::TextContent& t = tools_->text;
    const QString family = t.family.empty() ? defaultFontFamily() : QString::fromStdString(t.family);
    const QString key = tools_->mixedText(img::CharPatch::Family) ? QString() : family + QLatin1Char('\n') + QString::fromStdString(t.style);
    static QHash<QString, std::vector<FontAxis>> known;
    static const auto watch = QObject::connect(qGuiApp, &QGuiApplication::fontDatabaseChanged, [] { known.clear(); });
    if (!key.isEmpty() && !known.contains(key)) known.insert(key, fontAxes(family, QString::fromStdString(t.style)));
    const std::vector<FontAxis> shown = known.value(key);
    if (key != axesKey_ || shown.size() != axes_.size()) {
        axesKey_ = key;
        const bool same = std::ranges::equal(axes_, shown, [](const Axis& a, const FontAxis& b) { return a.tag == b.tag && a.min == b.min && a.max == b.max; });
        if (!same) {
            while (QLayoutItem* item = axesGrid_->takeAt(0)) {
                if (QWidget* w = item->widget()) {
                    w->hide();
                    w->deleteLater();
                }
                delete item;
            }
            axes_.clear();
            for (const FontAxis& a : shown) {
                Axis row{a.tag, a.min, a.max, new QSlider(Qt::Horizontal), new QDoubleSpinBox};
                const int at = static_cast<int>(axes_.size());
                auto* label = new QLabel(a.name);
                label->setBuddy(row.value);
                row.slider->setObjectName(QStringLiteral("axisSlider_") + QString::fromStdString(a.tag));
                row.value->setObjectName(QStringLiteral("axisValue_") + QString::fromStdString(a.tag));
                row.slider->setRange(0, kAxisSteps);
                row.slider->setTracking(false); // le texte suit au relâchement, le champ pendant le glisser
                row.value->setRange(a.min, a.max);
                const double span = a.max - a.min;
                row.value->setDecimals(span > 100 ? 0 : span > 5 ? 1 : 2);
                row.value->setSingleStep(span > 5 ? 1 : 0.05);
                row.value->setKeyboardTracking(false);
                for (QWidget* w : {static_cast<QWidget*>(row.slider), static_cast<QWidget*>(row.value)}) {
                    w->setToolTip(tr("Définir l'axe « %1 » de la police variable").arg(a.name));
                    w->setAccessibleName(a.name);
                }
                const auto at01 = [min = a.min, span](int v) { return min + span * v / kAxisSteps; };
                const auto choose = [this, tag = a.tag](double v) {
                    if (syncing_) return;
                    tools_->setTextAxis(tag, v);
                    refresh();
                    emit changed();
                };
                connect(row.slider, &QSlider::sliderMoved, row.value, [box = row.value, at01](int v) {
                    const QSignalBlocker b(box);
                    box->setSpecialValueText({});
                    box->setValue(at01(v));
                });
                // La valeur du champ, arrondie comme il la montre
                connect(row.slider, &QSlider::valueChanged, this, [box = row.value, at01, choose](int v) {
                    const double k = std::pow(10, box->decimals());
                    choose(std::round(at01(v) * k) / k);
                });
                connect(row.value, &QDoubleSpinBox::valueChanged, this, choose);
                axesGrid_->addWidget(label, at, 0);
                axesGrid_->addWidget(row.slider, at, 1);
                axesGrid_->addWidget(row.value, at, 2);
                axes_.push_back(std::move(row));
            }
        }
    }
    for (size_t i = 0; i < axes_.size() && i < shown.size(); ++i) {
        const Axis& a = axes_[i];
        const bool mixed = tools_->mixedAxis(a.tag);
        const double v = std::clamp(double(t.axis(a.tag).value_or(static_cast<float>(shown[i].start))), a.min, a.max);
        const QSignalBlocker b1(a.slider), b2(a.value);
        a.value->setSpecialValueText(mixed ? QStringLiteral(" ") : QString());
        a.value->setValue(mixed ? a.min : v);
        a.slider->setValue(static_cast<int>(std::lround((v - a.min) / (a.max - a.min) * kAxisSteps)));
    }
    axesBox_->setVisible(!axes_.empty());
}

// Réglages différents d'un caractère à l'autre : champ vide
QString CharacterPanel::sizeText() const { return tools_->mixedText(img::CharPatch::Size) ? QString() : tools_->textUnits.format(tools_->text.size); }

QString CharacterPanel::leadingText() const
{
    if (tools_->mixedText(img::CharPatch::Leading)) return {};
    return tools_->text.leading > 0 ? tools_->textUnits.format(tools_->text.leading) : tr("(Auto)");
}

QString CharacterPanel::kerningText() const
{
    const img::TextContent& t = tools_->text;
    if (tools_->mixedText(img::CharPatch::Kern)) return {};
    return t.kern != 0 || t.kerning == img::CharStyle::Kerning::Zero ? QString::number(t.kern) : kerning_->itemText(int(t.kerning));
}

QString CharacterPanel::trackingText() const { return tools_->mixedText(img::CharPatch::Tracking) ? QString() : QString::number(tools_->text.tracking); }

void CharacterPanel::refresh()
{
    syncing_ = true;
    const img::TextContent& t = tools_->text;
    const QString family = t.family.empty() ? defaultFontFamily() : QString::fromStdString(t.family);
    if (family_->currentFont().family() != family) family_->setCurrentFont(QFont(family));
    if (const QString shown = TypeFields::familyText(*tools_, family); family_->currentText() != shown) family_->setEditText(shown);
    fillStyles();
    if (TypeFields::missingFont(*tools_)) TypeFields::showMissingStyle(style_, *tools_);
    else if (tools_->mixedText(img::CharPatch::FontStyle)) style_->setCurrentIndex(-1);
    else {
        // Sans style explicite, montrer la face réellement dessinée. La première de la liste peut être ExtraBold.
        const QString name = t.style.empty() ? QFontInfo(QFont(family)).styleName() : QString::fromStdString(t.style);
        const int at = style_->findText(name);
        style_->setCurrentIndex(at >= 0 ? at : std::max(0, style_->findText(QStringLiteral("Regular"))));
    }
    refreshAxes();
    const auto& units = tools_->textUnits;
    units.choices(size_, 2, 1296);
    units.choices(leading_, 1, 5000);
    shift_->setSuffix(units.suffix());
    shift_->setDecimals(units.kind == 0 ? 1 : 3);
    shift_->setRange(-1296 * units.scale(), 1296 * units.scale());
    size_->setEditText(sizeText());
    leading_->setEditText(leadingText());
    kerning_->setEditText(kerningText());
    tracking_->setEditText(trackingText());
    // Valeurs différentes : la plus petite, montrée par un champ vide
    for (const auto& [box, field, value] : {std::tuple{vscale_, img::CharPatch::VScale, t.vscale}, {hscale_, img::CharPatch::HScale, t.hscale},
                                            {shift_, img::CharPatch::Shift, t.baselineShift}}) {
        const bool mixed = tools_->mixedText(field);
        box->setSpecialValueText(mixed ? QStringLiteral(" ") : QString());
        box->setValue(mixed ? box->minimum() : value * (box == shift_ ? units.scale() : 1.));
    }
    if (tsume_) {
        tsumeRow_->setVisible(QSettings().value(QStringLiteral("type/languageFeatures"), 0).toInt() == 1);
        tsume_->setValue(tools_->mixedText(img::CharPatch::Tsume) ? -1 : std::round(t.tsume * 100));
    }
    static constexpr uint8_t bits[8] = {img::TextContent::FauxBold,    img::TextContent::FauxItalic, img::TextContent::AllCaps,   img::TextContent::SmallCaps,
                                        img::TextContent::Superscript, img::TextContent::Subscript,  img::TextContent::Underline, img::TextContent::Strikethrough};
    for (int k = 0; k < 8; ++k) styles_[k]->setChecked(t.styles & bits[k]);
    for (int k = 0; k < 8; ++k) openType_[k]->setChecked(t.openType & kOpenTypeBits[k]);
    antialias_->setCurrentIndex(int(t.antialias));
    digits_->setCurrentIndex(tools_->mixedText(img::CharPatch::Digits) ? -1 : int(t.digits));
    // Langue : vide si elle diffère d'un caractère à l'autre, ou si elle n'est pas dans la liste
    language_->setCurrentIndex(tools_->mixedText(img::CharPatch::Language) ? -1 : language_->findData(QString::fromStdString(t.language)));
    const QColor c = QColor::fromRgbF(t.color[0], t.color[1], t.color[2]);
    const bool unknown = tools_->textMask || tools_->mixedText(img::CharPatch::Color); // « ? » noir sur blanc (PhotoCraft #19548, #12081)
    color_->setStyleSheet(QStringLiteral("QToolButton { background: %1; color: black; border: 1px solid #1e1e1e; }").arg(unknown ? QStringLiteral("#ffffff") : c.name()));
    color_->setText(unknown ? QStringLiteral("?") : QString()); // couleurs différentes
    syncing_ = false;
}

void CharacterPanel::read()
{
    if (syncing_) return;
    img::TextContent& t = tools_->text;
    // Corps et interlignage montrés au centième : un champ laissé tel quel garde sa valeur exacte
    TypeFields::SizeEntry size;
    if (size_->currentText() != sizeText()) {
        size = tools_->textUnits.readSize(size_);
        if (!size.points) {
            refresh();
            return size.warn(this);
        }
        tools_->setTextSize(*size.points);
    }
    if (leading_->currentText() != leadingText()) {
        // Texte non numérique : (Auto). Hors plage, la borne la plus proche et son alerte (PhotoCraft #17864)
        const double low = tools_->textUnits.kind == 0 ? 0.01 : 0.1, high = 5000;
        auto lead = tools_->textUnits.readLength(leading_);
        if (lead) lead = tools_->textUnits.atEnd(*lead, low, high);
        if (lead && (*lead < low || *lead > high) && size.warning.isEmpty()) size.warning = tools_->textUnits.outOfRange(*lead, low, high).warning;
        t.leading = lead ? static_cast<float>(std::clamp(*lead, low, high)) : 0.f;
        tools_->chooseText(img::CharPatch::Leading);
    }
    if (kerning_->currentText() != kerningText()) {
        const double v = valueOf(kerning_);
        const int named = std::max(0, kerning_->findText(kerning_->currentText().trimmed(), Qt::MatchFixedString));
        t.kern = std::isfinite(v) ? std::clamp(static_cast<int>(std::lround(v)), -1000, 10000) : 0;
        t.kerning = std::isfinite(v) ? img::CharStyle::Kerning::Zero : static_cast<img::CharStyle::Kerning>(std::min(named, 1));
        tools_->chooseText(img::CharPatch::Kern);
    }
    if (const double v = valueOf(tracking_); tracking_->currentText() != trackingText() && std::isfinite(v)) {
        t.tracking = static_cast<int>(std::lround(std::clamp(v, -1000., 10000.)));
        if ((v < -1000 || v > 10000) && size.warning.isEmpty())
            size.warning = TypeFields::rangeWarning(QStringLiteral("-1000"), QStringLiteral("10000"));
        tools_->chooseText(img::CharPatch::Tracking);
    }
    // Une échelle verticale de 0 % est ignorée, une horizontale gardée (le texte disparaît) ; entre 0 et 1 % : 1 % (PhotoCraft)
    const auto edited = [this](const QDoubleSpinBox* box, img::CharPatch::Field field) {
        if (!tools_->mixedText(field)) return true;
        if (box->value() == box->minimum()) return false; // champ vide
        tools_->chooseText(field);
        return true;
    };
    if (edited(vscale_, img::CharPatch::VScale) && vscale_->value() > 0) t.vscale = static_cast<float>(std::max(vscale_->value(), 1.0));
    if (edited(hscale_, img::CharPatch::HScale)) t.hscale = static_cast<float>(hscale_->value() > 0 ? std::max(hscale_->value(), 1.0) : 0);
    if (sender() == shift_ && edited(shift_, img::CharPatch::Shift))
        t.baselineShift = static_cast<float>(shift_->value() / tools_->textUnits.scale());
    static constexpr uint8_t bits[8] = {img::TextContent::FauxBold,    img::TextContent::FauxItalic, img::TextContent::AllCaps,   img::TextContent::SmallCaps,
                                        img::TextContent::Superscript, img::TextContent::Subscript,  img::TextContent::Underline, img::TextContent::Strikethrough};
    t.styles = 0;
    for (int k = 0; k < 8; ++k)
        if (styles_[k]->isChecked()) t.styles |= bits[k];
    for (int k = 0; k < 8; ++k) t.openType = openType_[k]->isChecked() ? t.openType | kOpenTypeBits[k] : t.openType & ~kOpenTypeBits[k];
    t.antialias = static_cast<img::TextContent::AntiAlias>(std::clamp(antialias_->currentIndex(), 0, 6));
    refresh(); // les champs montrent les valeurs retenues (« 12 pt », « (Auto) »)
    emit changed();
    size.warn(this);
}
