#include "paragraphpanel.h"

#include "icons.h"
#include "toolstate.h"

#include <QButtonGroup>
#include <QCheckBox>
#include <QDoubleSpinBox>
#include <QGridLayout>
#include <QHBoxLayout>
#include <QLabel>
#include <QToolButton>
#include <QVBoxLayout>

ParagraphPanel::ParagraphPanel(ToolState* tools, QWidget* parent) : QWidget(parent), tools_(tools)
{
    setObjectName(QStringLiteral("paragraphPanel"));
    auto* root = new QVBoxLayout(this);
    root->setContentsMargins(8, 8, 8, 8);
    root->setSpacing(8);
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
    connect(group, &QButtonGroup::idClicked, this, [this] { read(); });

    // Retraits et espaces
    auto* grid = new QGridLayout;
    grid->setHorizontalSpacing(8);
    grid->setVerticalSpacing(6);
    const QString labels[5] = {QStringLiteral("→|"), QStringLiteral("|←"), QStringLiteral("→¶"), QStringLiteral("↑¶"), QStringLiteral("↓¶")};
    const QString fieldTips[5] = {tr("Retrait marge gauche"), tr("Retrait marge droite"), tr("Retrait de première ligne"), tr("Ajouter un espace avant le paragraphe"),
                                  tr("Ajouter un espace après le paragraphe")};
    const int at[5][2] = {{0, 0}, {0, 1}, {1, 0}, {2, 0}, {2, 1}};
    for (int k = 0; k < 5; ++k) {
        auto* s = new QDoubleSpinBox;
        s->setToolTip(fieldTips[k]);
        s->setKeyboardTracking(false);
        fields_[k] = s;
        auto* cell = new QHBoxLayout;
        auto* l = new QLabel(labels[k]);
        l->setToolTip(fieldTips[k]);
        l->setStyleSheet(QStringLiteral("color: #b4b4b4;"));
        l->setFixedWidth(22);
        cell->addWidget(l);
        cell->addWidget(s, 1);
        grid->addLayout(cell, at[k][0], at[k][1]);
        connect(s, &QDoubleSpinBox::valueChanged, this, [this] { read(); });
    }
    root->addLayout(grid);
    hyphenate_ = new QCheckBox(tr("Césure"));
    hyphenate_->setEnabled(false); // pas encore faite : les lignes reviennent aux espaces
    root->addWidget(hyphenate_);
    root->addStretch();
    refresh();
}

void ParagraphPanel::refresh()
{
    syncing_ = true;
    const img::TextContent& t = tools_->text;
    using J = img::TextContent::Justify;
    const int k = t.justify == J::None ? int(t.align) : 2 + int(t.justify);
    align_[k]->setChecked(true);
    const float values[5] = {t.indentLeft, t.indentRight, t.indentFirst, t.spaceBefore, t.spaceAfter};
    const auto& units = tools_->textUnits;
    for (int i = 0; i < 5; ++i) {
        fields_[i]->setDecimals(units.kind == 0 ? 1 : 3);
        fields_[i]->setRange(i >= 3 ? 0 : -1296 * units.scale(), 1296 * units.scale());
        fields_[i]->setSuffix(units.suffix());
        fields_[i]->setValue(values[i] * units.scale());
    }
    hyphenate_->setChecked(t.hyphenate);
    syncing_ = false;
}

void ParagraphPanel::read()
{
    if (syncing_) return;
    img::TextContent& t = tools_->text;
    int k = 0;
    for (int i = 0; i < 7; ++i)
        if (align_[i]->isChecked()) k = i;
    // Les trois premiers boutons : alignement simple ; les autres : justification (la dernière ligne alignée comme dit)
    if (k < 3) {
        t.align = static_cast<img::TextContent::Align>(k);
        t.justify = img::TextContent::Justify::None;
    } else {
        t.justify = static_cast<img::TextContent::Justify>(k - 2);
        t.align = k == 4 ? img::TextContent::Align::Center : k == 5 ? img::TextContent::Align::Right : img::TextContent::Align::Left;
    }
    float* values[5] = {&t.indentLeft, &t.indentRight, &t.indentFirst, &t.spaceBefore, &t.spaceAfter};
    // Ne jamais réécrire les quatre autres mesures avec leurs valeurs arrondies à l'écran.
    for (int i = 0; i < 5; ++i)
        if (sender() == fields_[i]) *values[i] = static_cast<float>(fields_[i]->value() / tools_->textUnits.scale());
    emit changed();
}
