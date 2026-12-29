#include "paragraphpanel.h"

#include "icons.h"
#include "toolstate.h"
#include "typefields.h"

#include <QButtonGroup>
#include <QCheckBox>
#include <QDialog>
#include <QDialogButtonBox>
#include <QDoubleSpinBox>
#include <QEvent>
#include <QFormLayout>
#include <QFrame>
#include <QGridLayout>
#include <QHBoxLayout>
#include <QLabel>
#include <QMenu>
#include <QMessageBox>
#include <QPushButton>
#include <QRegularExpression>
#include <QSpinBox>
#include <QToolButton>
#include <QVBoxLayout>

#include <algorithm>
#include <array>
#include <iterator>
#include <span>
#include <tuple>
#include <utility>

namespace {
// OK, dans une boîte à champs bornés : la valeur ramenée dans ses bornes et son alerte se voient d'abord (PhotoCraft #29152)
// Un texte verrouillé garde la boîte ouverte, avec ses valeurs (PhotoCraft #29164)
void acceptWithin(QDialog& d, QDialogButtonBox* buttons, const std::function<QString()>& refusal, const std::function<bool()>& changes)
{
    QObject::connect(buttons, &QDialogButtonBox::accepted, &d, [&d, buttons, refusal, changes] {
        bool owed = false;
        for (QDoubleSpinBox* box : d.findChildren<QDoubleSpinBox*>()) {
            auto* f = dynamic_cast<TypeFields::LimitSpin*>(box);
            if (!f) continue;
            f->interpretText();
            owed = owed || f->owed;
        }
        if (owed || !buttons->button(QDialogButtonBox::Ok)->isEnabled()) return; // la valeur lue à l'instant peut l'avoir grisé
        if (const QString why = refusal && changes() ? refusal() : QString(); !why.isEmpty()) QMessageBox::warning(&d, QStringLiteral("Imagine"), why);
        else d.accept();
    });
    QObject::connect(buttons, &QDialogButtonBox::rejected, &d, &QDialog::reject);
}

// Aperçu : le texte en cours de saisie montre les valeurs de la boîte, le document ne change qu'avec OK
QCheckBox* previewBox(const char* name, bool editing)
{
    auto* preview = new QCheckBox(ParagraphPanel::tr("Aperçu"));
    preview->setObjectName(QLatin1String(name));
    preview->setEnabled(editing);
    preview->setChecked(editing);
    if (!editing) preview->setToolTip(ParagraphPanel::tr("Disponible pendant la saisie d'un texte"));
    return preview;
}
} // namespace

QDoubleSpinBox* ParagraphPanel::field(int k) const { return fields_[k]; }

ParagraphPanel::ParagraphPanel(ToolState* tools, QWidget* parent, bool properties) : QWidget(parent), tools_(tools)
{
    setObjectName(properties ? QStringLiteral("propertiesParagraph") : QStringLiteral("paragraphPanel"));
    auto* root = new QVBoxLayout(this);
    const int margin = properties ? 0 : 8;
    root->setContentsMargins(margin, margin, margin, margin);
    root->setSpacing(properties ? 2 : 8);
    // Alignements, dans l'ordre de Photoshop
    auto* row = new QHBoxLayout;
    row->setSpacing(2);
    auto* group = new QButtonGroup(this);
    const char* icon[7] = {"text-align-start", "text-align-center", "text-align-end", "justify-last-left", "justify-last-center", "justify-last-right", "justify-all"};
    const QString tips[7] = {tr("Aligner le texte à gauche"), tr("Centrer le texte"), tr("Aligner le texte à droite"),
                             tr("Justifier la dernière ligne à gauche"), tr("Justifier la dernière ligne au centre"),
                             tr("Justifier la dernière ligne à droite"), tr("Tout justifier")};
    for (int k = 0; k < 7; ++k) {
        auto* b = new QToolButton;
        b->setIcon(icons::get(QLatin1String(icon[k])));
        b->setIconSize({16, 16});
        if (properties) b->setFixedSize(24, 21);
        b->setToolTip(tips[k]);
        b->setCheckable(true);
        b->setAutoRaise(true);
        group->addButton(b, k);
        align_[k] = b;
        row->addWidget(b);
        if (k == 2) row->addSpacing(8);
    }
    row->addStretch();
    root->addLayout(row);
    connect(group, &QButtonGroup::idClicked, this, &ParagraphPanel::readAlign);

    // Sens (PhotoCraft) : celui de la première lettre, ou choisi
    auto* directions = new QHBoxLayout;
    directions->setSpacing(2);
    auto* sense = new QButtonGroup(this);
    const char* senseIcon[3] = {"pilcrow", "pilcrow-right", "pilcrow-left"};
    const QString senseTips[3] = {tr("Sens automatique du paragraphe"), tr("Paragraphe de gauche à droite"), tr("Paragraphe de droite à gauche")};
    for (int k = 0; k < 3; ++k) {
        auto* b = new QToolButton;
        b->setIcon(icons::get(QLatin1String(senseIcon[k])));
        b->setIconSize({16, 16});
        if (properties) b->setFixedSize(24, 21);
        b->setToolTip(senseTips[k]);
        b->setCheckable(true);
        b->setAutoRaise(true);
        sense->addButton(b, k);
        direction_[k] = b;
        directions->addWidget(b);
    }
    directions->addStretch();
    root->addLayout(directions);
    connect(sense, &QButtonGroup::idClicked, this, [this](int k) {
        tools_->text.direction = static_cast<img::ParaStyle::Direction>(k);
        tools_->paraChosen |= img::ParaPatch::Direction;
        emit changed();
    });

    // Retraits et espaces
    auto* grid = new QGridLayout;
    grid->setHorizontalSpacing(8);
    grid->setVerticalSpacing(properties ? 2 : 6);
    grid->setColumnStretch(0, 1);
    grid->setColumnStretch(1, 1);
    const QString labels[5] = {QStringLiteral("→|"), QStringLiteral("|←"), QStringLiteral("→¶"), QStringLiteral("↑¶"), QStringLiteral("↓¶")};
    const QString fieldTips[5] = {tr("Retrait marge gauche"), tr("Retrait marge droite"), tr("Retrait de première ligne"), tr("Ajouter un espace avant le paragraphe"),
                                  tr("Ajouter un espace après le paragraphe")};
    const int at[5][2] = {{0, 0}, {0, 1}, {1, 0}, {2, 0}, {2, 1}};
    for (int k = 0; k < 5; ++k) {
        auto* s = new TypeFields::LimitSpin;
        s->alertEmpty = true;
        s->setToolTip(fieldTips[k]);
        s->installEventFilter(this);
        if (properties) s->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Fixed);
        s->setKeyboardTracking(false);
        fields_[k] = s;
        auto* cell = new QHBoxLayout;
        auto* l = new QLabel(labels[k]);
        l->setToolTip(fieldTips[k]);
        l->setBuddy(s);
        l->setStyleSheet(QStringLiteral("color: #b4b4b4;"));
        l->setFixedWidth(22);
        cell->addWidget(l);
        cell->addWidget(s, 1);
        grid->addLayout(cell, at[k][0], at[k][1]);
        connect(s, &QDoubleSpinBox::valueChanged, this, [this, k] { readField(k); });
    }
    root->addLayout(grid);
    // Césure (PhotoCraft #8942) : les mots d'un cadre se coupent dans leur langue ; aussi Alt + Maj + Ctrl + H
    hyphenate_ = new QCheckBox(tr("Césure"));
    hyphenate_->setObjectName(QStringLiteral("paragraphHyphenate"));
    hyphenate_->setToolTip(tr("Couper les mots en fin de ligne, dans la langue du texte"));
    connect(hyphenate_, &QCheckBox::clicked, this, [this](bool on) {
        hyphenate_->setTristate(false);
        tools_->text.hyphenate = on;
        tools_->paraChosen |= img::ParaPatch::Hyphenate;
        emit changed();
    });
    root->addWidget(hyphenate_);
    if (!properties) {
        // Listes : le bouton enfoncé retire la sienne (PhotoCraft #26175)
        using List = img::TextContent::List;
        auto* lists = new QHBoxLayout;
        lists->setSpacing(2);
        lists->addWidget(new QLabel(tr("Listes :")));
        for (const auto& [k, name, tip, list] : {std::tuple{0, "list", tr("Liste à puces"), List::Bullet}, std::tuple{1, "list-ordered", tr("Liste numérotée"), List::Decimal}}) {
            auto* b = list_[k] = new QToolButton;
            b->setIcon(icons::get(QLatin1String(name)));
            b->setIconSize({16, 16});
            b->setToolTip(tip);
            b->setAccessibleName(tip);
            b->setCheckable(true);
            b->setAutoRaise(true);
            lists->addWidget(b);
            connect(b, &QToolButton::clicked, this, [this, list](bool on) {
                tools_->setTextList(on ? list : List::None);
                emit changed();
            });
        }
        lists->addStretch();
        root->addLayout(lists);
        root->addStretch();
    }
    refresh();
}

void ParagraphPanel::setTarget(bool point, bool vertical)
{
    // Seul un cadre de paragraphe donne une largeur de justification.
    for (int k = 3; k < 7; ++k) align_[k]->setEnabled(!point);
    const char* names[] = {"text-align-start", "text-align-center", "text-align-end"};
    for (int k = 0; k < 3; ++k) {
        const auto icon = icons::get(QLatin1String(names[k]));
        align_[k]->setIcon(vertical ? QIcon(icon.pixmap(16, 16).transformed(QTransform().rotate(90))) : icon);
    }
    align_[0]->setToolTip(vertical ? tr("Aligner le texte en haut") : tr("Aligner le texte à gauche"));
    align_[2]->setToolTip(vertical ? tr("Aligner le texte en bas") : tr("Aligner le texte à droite"));
}

// Le nom d'un champ se lit au survol, pas pendant la saisie, qu'il cacherait (PhotoCraft #31467)
bool ParagraphPanel::eventFilter(QObject* object, QEvent* event)
{
    const auto* field = event->type() == QEvent::ToolTip ? qobject_cast<QWidget*>(object) : nullptr;
    return (field && field->hasFocus()) || QWidget::eventFilter(object, event);
}

void ParagraphPanel::refresh()
{
    syncing_ = true;
    using P = img::ParaPatch;
    const img::TextContent& t = tools_->text;
    const auto press = [](std::span<QToolButton* const> buttons, int k) { // -1 : des paragraphes différents, aucun bouton enfoncé
        QButtonGroup* group = buttons.front()->group();
        group->setExclusive(false);
        for (size_t i = 0; i < buttons.size(); ++i) buttons[i]->setChecked(int(i) == k);
        group->setExclusive(true);
    };
    press(align_, tools_->textAlign());
    press(direction_, tools_->mixedParagraph(P::Direction) ? -1 : int(t.direction));
    if (const auto list = tools_->textList(); list_[0]) {
        list_[0]->setChecked(img::TextContent::bulleted(list));
        list_[1]->setChecked(list != img::TextContent::List::None && !img::TextContent::bulleted(list));
    }
    const bool mixedHyphens = tools_->mixedParagraph(P::Hyphenate);
    hyphenate_->setTristate(mixedHyphens);
    hyphenate_->setCheckState(mixedHyphens ? Qt::PartiallyChecked : t.hyphenate ? Qt::Checked : Qt::Unchecked);
    const float values[5] = {t.indentLeft, t.indentRight, t.indentFirst, t.spaceBefore, t.spaceAfter};
    const auto& units = tools_->textUnits;
    for (int i = 0; i < 5; ++i) {
        fields_[i]->setDecimals(units.kind == 0 ? 1 : 3);
        // Paragraphes différents : la plus petite valeur, montrée par un champ vide
        const bool mixed = tools_->mixedParagraph(P::IndentLeft << i);
        // Une saisie refusée le dit, comme dans le panneau Caractère ; dans une autre unité que les points, la borne se pose
        // sans un mot (PhotoCraft #31463)
        fields_[i]->alerts = units.kind == 0;
        fields_[i]->least = -1296 * units.scale();
        fields_[i]->setRange(-1296 * units.scale() - (mixed ? 1 : 0), // espaces avant et après compris (PhotoCraft #31462)
                             1296 * units.scale());
        fields_[i]->setSuffix(units.suffix());
        fields_[i]->setSpecialValueText(mixed ? QStringLiteral(" ") : QString());
        fields_[i]->setValue(mixed ? fields_[i]->minimum() : values[i] * units.scale());
    }
    syncing_ = false;
}

void ParagraphPanel::fillMenu(QMenu& menu, bool text)
{
    menu.addAction(tr("Justification…"), this, &ParagraphPanel::editJustification)->setObjectName(QStringLiteral("paragraphJustification"));
    menu.addAction(tr("Césure…"), this, &ParagraphPanel::editHyphenation)->setObjectName(QStringLiteral("paragraphHyphenation"));
    // Des paragraphes différents : rien de coché, et la ligne le leur donne à tous
    auto* hanging = menu.addAction(tr("Ponctuation marginale romaine"));
    hanging->setObjectName(QStringLiteral("paragraphHanging"));
    hanging->setCheckable(true);
    hanging->setChecked(tools_->text.hangingPunctuation && !tools_->mixedParagraph(img::ParaPatch::Hanging));
    connect(hanging, &QAction::triggered, this, [this](bool on) {
        tools_->text.hangingPunctuation = on;
        tools_->paraChosen |= img::ParaPatch::Hanging;
        emit changed();
    });
    menu.addSeparator();
    menu.addAction(tr("Réinitialiser le paragraphe"), this, &ParagraphPanel::resetRequested)->setEnabled(text);
}

// L'interlignage automatique des paragraphes, en pourcentage du corps, de 0 à 500 % (PhotoCraft #29165), et les espacements
// des mots, des lettres et des glyphes (#29156), que PhotoCraft n'offre qu'en commande. Une valeur hors des bornes, lue dans un
// fichier, reste permise
void ParagraphPanel::editJustification()
{
    using P = img::ParaPatch;
    QDialog d(window());
    d.setObjectName(QStringLiteral("justificationDialog"));
    d.setWindowTitle(tr("Justification"));
    auto* form = new QFormLayout(&d);
    using Spacing = img::ParaStyle::Spacing;
    using Range = Spacing::Range;
    const Spacing start = tools_->text.spacing;
    struct Row {
        QString label;
        const char* name;
        Range Spacing::*range;
        std::array<float, 2> limits;
    };
    const Row rows[] = {{tr("Espacement des mots :"), "wordSpacing", &Spacing::word, Spacing::kWord},
                        {tr("Espacement des lettres :"), "letterSpacing", &Spacing::letter, Spacing::kLetter},
                        {tr("Largeur des glyphes :"), "glyphSpacing", &Spacing::glyph, Spacing::kGlyph}};
    static constexpr std::pair<const char*, float Range::*> parts[] = {{"Least", &Range::least}, {"Ideal", &Range::ideal}, {"Most", &Range::most}};
    auto* grid = new QGridLayout;
    const QString heads[] = {tr("Minimum"), tr("Optimal"), tr("Maximum")};
    for (int k = 0; k < 3; ++k) grid->addWidget(new QLabel(heads[k]), 0, k + 1);
    std::array<std::array<QDoubleSpinBox*, 3>, 3> fields{};
    std::array<std::array<double, 3>, 3> before{};
    for (size_t r = 0; r < 3; ++r) {
        grid->addWidget(new QLabel(rows[r].label), static_cast<int>(r) + 1, 0);
        for (size_t k = 0; k < 3; ++k) {
            const double value = double{start.*rows[r].range.*parts[k].second} * 100;
            auto* f = fields[r][k] = new TypeFields::LimitSpin;
            f->setObjectName(QLatin1String(rows[r].name) + QLatin1String(parts[k].first));
            f->setAccessibleName(rows[r].label + QLatin1Char(' ') + heads[k]);
            f->setKeyboardTracking(k == 1); // un maximum à demi tapé entraînerait la valeur optimale
            f->setDecimals(1);
            f->setSuffix(tr(" %"));
            f->setRange(std::min(rows[r].limits[0] * 100.0, value), std::max(rows[r].limits[1] * 100.0, value));
            f->setValue(value);
            before[r][k] = f->value();
            grid->addWidget(f, static_cast<int>(r) + 1, static_cast<int>(k) + 1);
        }
    }
    auto* line = new QFrame;
    line->setFrameShape(QFrame::HLine);
    line->setFrameShadow(QFrame::Sunken);
    grid->addWidget(line, 4, 0, 1, 4);
    auto* field = new TypeFields::LimitSpin;
    field->setObjectName(QStringLiteral("autoLeading"));
    field->setDecimals(1);
    field->setSuffix(tr(" %"));
    const bool mixed = tools_->mixedParagraph(P::AutoLeading); // valeurs différentes : un champ vide, qui les garde
    field->setRange(mixed ? -1 : 0, img::ParaStyle::kMaxAutoLeading);
    if (mixed) field->setSpecialValueText(QStringLiteral(" "));
    field->setValue(mixed ? -1 : double{tools_->text.autoLeading});
    const double shown = field->value();
    grid->addWidget(new QLabel(tr("Interlignage auto :")), 5, 0);
    grid->addWidget(field, 5, 1);
    form->addRow(grid);
    if (tools_->mixedParagraph(P::Spacings)) {
        auto* note = new QLabel(tr("Les paragraphes sélectionnés ont des espacements différents. Une modification leur donne à tous ceux-ci."));
        note->setObjectName(QStringLiteral("spacingMixed"));
        note->setWordWrap(true);
        form->addRow(note);
    }
    auto* order = new QLabel(tr("La valeur optimale doit être entre le minimum et le maximum."));
    order->setObjectName(QStringLiteral("spacingOrder"));
    order->setWordWrap(true);
    order->hide();
    form->addRow(order);
    auto* buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel);
    const bool editing = editingText && editingText();
    auto* preview = previewBox("justificationPreview", editing);
    form->addRow(preview);
    form->addRow(buttons);
    // Ce que la boîte change depuis son ouverture, sans réécrire arrondies les valeurs laissées
    const auto edited = [&] {
        P change;
        change.value.spacing = start;
        for (size_t r = 0; r < 3; ++r)
            for (size_t k = 0; k < 3; ++k)
                if (fields[r][k]->value() != before[r][k]) change.value.spacing.*rows[r].range.*parts[k].second = static_cast<float>(fields[r][k]->value() / 100);
        if (change.value.spacing != start) change.fields |= P::Spacings;
        change.value.autoLeading = static_cast<float>(field->value());
        if (field->value() != shown && field->value() >= 0) change.fields |= P::AutoLeading;
        return change;
    };
    const auto show = [&] {
        bool changed = false;
        for (size_t r = 0; r < 3; ++r)
            for (size_t k = 0; k < 3; ++k) changed = changed || fields[r][k]->value() != before[r][k];
        const bool sorted = std::ranges::all_of(fields, [](const auto& f) { return f[0]->value() <= f[1]->value() && f[1]->value() <= f[2]->value(); });
        order->setVisible(changed && !sorted);
        buttons->button(QDialogButtonBox::Ok)->setEnabled(!changed || sorted);
        if (editing) emit previewRequested(preview->isChecked() && (!changed || sorted) ? edited() : P{});
    };
    // Un minimum ou un maximum qui dépasse la valeur optimale l'entraîne ; elle revient avec lui, Échap d'un glissement compris
    // (PhotoCraft #29164)
    std::array<double, 3> wanted{};
    for (size_t r = 0; r < 3; ++r) {
        wanted[r] = fields[r][1]->value();
        connect(fields[r][1], &QDoubleSpinBox::valueChanged, &d, [&, r](double v) { wanted[r] = v, show(); });
        for (const size_t k : {size_t{0}, size_t{2}})
            connect(fields[r][k], &QDoubleSpinBox::valueChanged, &d, [&, r] {
                const QSignalBlocker quiet(fields[r][1]);
                if (fields[r][0]->value() <= fields[r][2]->value()) fields[r][1]->setValue(std::clamp(wanted[r], fields[r][0]->value(), fields[r][2]->value()));
                show();
            });
    }
    connect(field, &QDoubleSpinBox::valueChanged, &d, show);
    connect(preview, &QCheckBox::toggled, &d, show);
    acceptWithin(d, buttons, refusal, [&] { return edited().fields != 0; });
    const bool ok = d.exec() == QDialog::Accepted;
    if (editing) emit previewRequested({});
    const P change = edited();
    if (!ok || !change.fields) return;
    change.apply(tools_->text);
    tools_->paraChosen |= change.fields;
    emit changed();
}

// La césure et ses limites (PhotoCraft #29151, #29152), aux bornes de Photoshop. Une valeur hors de ces bornes, lue dans un
// fichier, reste permise. Une limite que les paragraphes n'ont pas tous reste vide, et chacun garde la sienne si on n'y touche
// pas. Pendant une saisie, l'aperçu les montre sans toucher au texte avant OK
void ParagraphPanel::editHyphenation()
{
    using P = img::ParaPatch;
    using Limits = img::ParaStyle::Hyphenation;
    const Limits start = tools_->text.hyphenation;
    QDialog d(window());
    d.setObjectName(QStringLiteral("hyphenationDialog"));
    d.setWindowTitle(tr("Césure"));
    auto* form = new QFormLayout(&d);
    // Des paragraphes qui ne s'accordent pas : une case à demi cochée, qui les garde
    auto* on = new QCheckBox(tr("Césure"));
    on->setObjectName(QStringLiteral("hyphenOn"));
    on->setToolTip(tr("Laisse les mots longs se couper en fin de ligne"));
    on->setChecked(tools_->text.hyphenate);
    if (tools_->mixedParagraph(P::Hyphenate)) {
        on->setTristate(true);
        on->setCheckState(Qt::PartiallyChecked);
    }
    const Qt::CheckState wasOn = on->checkState();
    form->addRow(on);
    struct Row {
        QString label, tip;
        const char* name;
        int Limits::*value;
        P::Field field;
        int least, most;
        int more = 0; // la longueur d'un mot est gardée une lettre au-dessus de celle montrée, comme par Photoshop
    };
    const Row rows[] = {{tr("Mots de plus de :"), tr("Les mots de cette longueur au plus ne se coupent pas"), "hyphenWordSize", &Limits::wordSize, P::HyphenWordSize, 2, 25, 1},
                        {tr("Après les premières :"), tr("Lettres d'un mot gardées au moins devant le trait d'union"), "hyphenAfterFirst", &Limits::afterFirst, P::HyphenAfterFirst, 1, 15},
                        {tr("Avant les dernières :"), tr("Lettres d'un mot portées au moins à la ligne suivante"), "hyphenBeforeLast", &Limits::beforeLast, P::HyphenBeforeLast, 1, 15},
                        {tr("Traits d'union de suite :"), tr("Lignes de suite qui peuvent finir par un trait d'union"), "hyphenLimit", &Limits::limit, P::HyphenLimit, 0, 25}};
    // Des paragraphes qui n'ont pas la même : un champ vide, un cran sous sa borne
    const auto blank = [](TypeFields::LimitSpin* f, double least, double most) {
        f->setRange(least - 1, most);
        f->least = least;
        f->setSpecialValueText(QStringLiteral(" "));
        f->setValue(least - 1);
    };
    TypeFields::LimitSpin* fields[std::size(rows)];
    double shown[std::size(rows)];
    for (size_t k = 0; k < std::size(rows); ++k) {
        const int value = start.*rows[k].value - rows[k].more;
        auto* f = fields[k] = new TypeFields::LimitSpin;
        f->setObjectName(QLatin1String(rows[k].name));
        f->setToolTip(rows[k].tip);
        f->setDecimals(0);
        f->alertUnit = false;
        if (k < 3) f->setSuffix(tr(" lettres"));
        if (tools_->mixedParagraph(rows[k].field)) blank(f, rows[k].least, rows[k].most);
        else {
            f->setRange(std::min(rows[k].least, value), std::max(rows[k].most, value));
            if (k == 3) f->setSpecialValueText(tr("Sans limite"));
            f->setValue(value);
        }
        shown[k] = f->value();
        form->addRow(rows[k].label, f);
    }
    fields[0]->selectAll();
    // La zone se compte en pixels du document, quelle que soit sa résolution (comme PhotoCraft) : ses points valent un pixel
    TypeFields::Units units = tools_->textUnits;
    units.dpi = 72;
    auto* zone = new TypeFields::LimitSpin;
    zone->setObjectName(QStringLiteral("hyphenZone"));
    zone->setDecimals(units.kind == 0 ? 1 : 3);
    zone->setSuffix(units.suffix());
    const double widest = std::max(720.0, double{start.zone}) * units.scale();
    if (tools_->mixedParagraph(P::HyphenZone)) blank(zone, 0, widest);
    else {
        zone->setRange(0, widest);
        zone->setValue(start.zone * units.scale());
    }
    zone->setToolTip(tr("Place laissée en fin de ligne sous laquelle le mot descend entier. Sans effet sur un texte justifié."));
    const double shownZone = zone->value();
    form->addRow(tr("Zone de césure :"), zone);
    auto* capitals = new QCheckBox(tr("Couper les mots à majuscule"));
    capitals->setObjectName(QStringLiteral("hyphenCapitals"));
    capitals->setChecked(start.capitalized);
    if (tools_->mixedParagraph(P::HyphenCapitalized)) {
        capitals->setTristate(true);
        capitals->setCheckState(Qt::PartiallyChecked);
    }
    const Qt::CheckState wereCapitals = capitals->checkState();
    form->addRow(capitals);
    auto* buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel);
    const bool editing = editingText && editingText();
    auto* preview = previewBox("hyphenPreview", editing);
    form->addRow(preview);
    form->addRow(buttons);
    const auto grey = [&] {
        for (QWidget* f : d.findChildren<QWidget*>(QRegularExpression(QStringLiteral("^hyphen(WordSize|AfterFirst|BeforeLast|Limit|Zone|Capitals)$"))))
            f->setEnabled(on->checkState() != Qt::Unchecked);
    };
    grey();
    // Ce que la boîte change depuis son ouverture, limite par limite ; sans réécrire arrondie la zone laissée
    const auto edited = [&] {
        P change;
        change.value.hyphenate = on->isChecked();
        change.value.hyphenation = start;
        Limits& limits = change.value.hyphenation;
        const auto give = [&change](bool touched, P::Field field, auto& to, auto value) {
            if (!touched) return;
            to = static_cast<std::remove_reference_t<decltype(to)>>(value);
            change.fields |= field;
        };
        for (size_t k = 0; k < std::size(rows); ++k)
            give(fields[k]->value() != shown[k] && fields[k]->value() >= rows[k].least, rows[k].field, limits.*rows[k].value, fields[k]->value() + rows[k].more);
        give(zone->value() != shownZone && zone->value() >= 0, P::HyphenZone, limits.zone, zone->value() / units.scale());
        give(capitals->checkState() != wereCapitals && capitals->checkState() != Qt::PartiallyChecked, P::HyphenCapitalized, limits.capitalized, capitals->isChecked());
        if (on->checkState() != wasOn && on->checkState() != Qt::PartiallyChecked) change.fields |= P::Hyphenate;
        return change;
    };
    const auto show = [&] {
        grey();
        if (editing) emit previewRequested(preview->isChecked() ? edited() : P{});
    };
    for (QDoubleSpinBox* f : d.findChildren<QDoubleSpinBox*>()) connect(f, &QDoubleSpinBox::valueChanged, &d, show);
    for (QCheckBox* box : {on, capitals, preview}) connect(box, &QCheckBox::stateChanged, &d, show);
    acceptWithin(d, buttons, refusal, [&] { return edited().fields != 0; });
    const bool ok = d.exec() == QDialog::Accepted;
    if (editing) emit previewRequested({});
    const P change = edited();
    if (!ok || !change.fields) return;
    change.apply(tools_->text);
    tools_->paraChosen |= change.fields;
    emit changed();
}

void ParagraphPanel::readAlign(int k)
{
    if (syncing_) return;
    tools_->setTextAlign(k);
    emit changed();
}

void ParagraphPanel::readField(int i)
{
    if (syncing_ || (tools_->mixedParagraph(img::ParaPatch::IndentLeft << i) && fields_[i]->value() == fields_[i]->minimum())) return;
    // Ne jamais réécrire les quatre autres mesures avec leurs valeurs arrondies à l'écran.
    img::TextContent& t = tools_->text;
    float* values[5] = {&t.indentLeft, &t.indentRight, &t.indentFirst, &t.spaceBefore, &t.spaceAfter};
    *values[i] = static_cast<float>(std::max(fields_[i]->value() / tools_->textUnits.scale(), -1296.0));
    tools_->paraChosen |= img::ParaPatch::IndentLeft << i;
    emit changed();
}
