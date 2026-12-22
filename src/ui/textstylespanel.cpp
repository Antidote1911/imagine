#include "textstylespanel.h"

#include "core/document.h"
#include "core/textstyles.h"
#include "icons.h"
#include "session.h"
#include "toolstate.h"

#include <QCheckBox>
#include <functional>
#include <QComboBox>
#include <QDialog>
#include <QDialogButtonBox>
#include <QDoubleSpinBox>
#include <QFontComboBox>
#include <QFormLayout>
#include <QHBoxLayout>
#include <QLineEdit>
#include <QListWidget>
#include <QMenu>
#include <QSignalBlocker>
#include <QToolButton>
#include <QVBoxLayout>

namespace {
constexpr int kNameRole = Qt::UserRole + 1;
}

TextStylesPanel::TextStylesPanel(ToolState* tools, bool paragraph, QWidget* parent) : QWidget(parent), tools_(tools), paragraph_(paragraph)
{
    auto* layout = new QVBoxLayout(this);
    layout->setContentsMargins(4, 4, 4, 4);
    list_ = new QListWidget;
    list_->setObjectName(paragraph ? QStringLiteral("paragraphStylesList") : QStringLiteral("characterStylesList"));
    layout->addWidget(list_, 1);
    connect(list_, &QListWidget::itemClicked, this, [this](QListWidgetItem* item) { applyStyle(item->data(kNameRole).toString().toStdString()); });
    connect(list_, &QListWidget::itemDoubleClicked, this, [this](QListWidgetItem* item) { editOptions(item->data(kNameRole).toString().toStdString()); });
    auto* row = new QHBoxLayout;
    row->setSpacing(0);
    row->addStretch();
    const auto button = [row](const char* name, const char* icon, const QString& tip) {
        auto* b = new QToolButton;
        b->setObjectName(QLatin1String(name));
        b->setIcon(icons::get(QLatin1String(icon)));
        b->setToolTip(tip);
        b->setAutoRaise(true);
        row->addWidget(b);
        return b;
    };
    clear_ = button("styleClearOverride", "eraser", tr("Effacer le remplacement"));
    redefine_ = button("styleRedefine", "check", paragraph ? tr("Redéfinir le style de paragraphe en fusionnant les remplacements")
                                                         : tr("Redéfinir le style de caractère en fusionnant les remplacements"));
    new_ = button("styleNew", "square-plus", paragraph ? tr("Créer un style de paragraphe") : tr("Créer un style de caractère"));
    delete_ = button("styleDelete", "trash-2", paragraph ? tr("Supprimer le style de paragraphe") : tr("Supprimer le style de caractère"));
    layout->addLayout(row);
    connect(clear_, &QToolButton::clicked, this, &TextStylesPanel::clearOverride);
    connect(redefine_, &QToolButton::clicked, this, &TextStylesPanel::redefine);
    connect(new_, &QToolButton::clicked, this, &TextStylesPanel::createStyle);
    connect(delete_, &QToolButton::clicked, this, &TextStylesPanel::deleteSelected);
    refresh();
}

void TextStylesPanel::setSession(Session* session)
{
    if (session_) disconnect(session_, nullptr, this, nullptr);
    session_ = session;
    if (session_) {
        connect(session_, &Session::layersChanged, this, &TextStylesPanel::refresh);
        connect(session_, &Session::historyChanged, this, &TextStylesPanel::refresh);
    }
    refresh();
}

std::vector<int> TextStylesPanel::textLayers() const
{
    std::vector<int> out;
    if (!session_) return out;
    const img::Document& d = session_->doc();
    for (int i : d.selectedLayers())
        if (d.layer(i).text) out.push_back(i);
    if (out.empty() && d.activeLayer() && d.activeLayer()->text) out.push_back(d.active());
    return out;
}

std::string TextStylesPanel::selectedName() const
{
    const QListWidgetItem* item = list_->currentItem();
    return item ? item->data(kNameRole).toString().toStdString() : std::string();
}

void TextStylesPanel::refresh()
{
    const QSignalBlocker block(list_);
    list_->clear();
    const img::TextStyles empty;
    const img::TextStyles& styles = session_ ? session_->doc().textStyles : empty;
    // Le style du calque de texte actif (sinon celui de l'outil Texte)
    const img::Layer* l = session_ ? session_->doc().activeLayer() : nullptr;
    const std::optional<img::TextContent> edited = editing_.text ? editing_.text() : std::nullopt;
    const img::TextContent& current = edited ? *edited : l && l->text ? *l->text : tools_->text;
    const std::string& used = paragraph_ ? current.paraStyle : current.charStyle;
    const bool overridden = l && l->text && img::textStyleOverridden(styles, current, paragraph_);
    const auto add = [&](const std::string& name, const QString& shown) {
        auto* item = new QListWidgetItem(shown + (name == used && overridden ? QStringLiteral("+") : QString()), list_);
        item->setData(kNameRole, QString::fromStdString(name));
        if (name == used) list_->setCurrentItem(item);
    };
    add(std::string(), paragraph_ ? tr("Style de paragraphe de base") : tr("Aucun"));
    for (const img::TextStyle& s : paragraph_ ? styles.paragraph : styles.character) add(s.name, QString::fromStdString(s.name));
    const bool doc = session_ != nullptr;
    const bool named = !selectedName().empty();
    clear_->setEnabled(overridden);
    redefine_->setEnabled(doc && l && l->text && (named || paragraph_) && overridden);
    new_->setEnabled(doc);
    delete_->setEnabled(doc && named);
}

void TextStylesPanel::applyStyle(const std::string& name)
{
    if (editing_.apply && editing_.apply(name)) return refresh();
    const std::vector<int> layers = textLayers();
    if (!session_ || layers.empty()) {
        // Sans calque de texte : le style va aux réglages de l'outil Texte (le prochain texte)
        const img::TextStyles empty;
        tools_->text = img::withTextStyle(session_ ? session_->doc().textStyles : empty, tools_->text, paragraph_, name);
        emit toolTextChanged();
        refresh();
        return;
    }
    session_->editTextStyles([&](img::Document& d) { return img::applyTextStyle(d, paragraph_, name, layers); },
                             paragraph_ ? tr("Appliquer le style de paragraphe") : tr("Appliquer le style de caractère"));
    refresh();
}

void TextStylesPanel::clearOverride()
{
    const std::vector<int> layers = textLayers();
    if (!session_ || layers.empty()) return;
    const img::TextContent& t = *session_->doc().layer(layers.front()).text;
    if (const auto edited = editing_.text ? editing_.text() : std::nullopt) return applyStyle(paragraph_ ? edited->paraStyle : edited->charStyle);
    session_->editTextStyles([&, name = t.charStyle](img::Document& d) {
        return paragraph_ ? img::clearParagraphOverrides(d, layers) : img::applyTextStyle(d, false, name, layers);
    }, tr("Effacer le remplacement"));
}

void TextStylesPanel::redefine()
{
    const std::vector<int> layers = textLayers();
    if (!session_ || layers.empty()) return;
    const img::TextContent t = *session_->doc().layer(layers.front()).text;
    const std::string name = paragraph_ ? t.paraStyle : t.charStyle;
    session_->editTextStyles([&](img::Document& d) { return img::redefineTextStyle(d, paragraph_, name, t); },
                             paragraph_ ? tr("Redéfinir le style de paragraphe") : tr("Redéfinir le style de caractère"));
}

void TextStylesPanel::createStyle()
{
    if (!session_) return;
    // D'après le calque de texte actif, sinon d'après les réglages de l'outil Texte
    const std::vector<int> layers = textLayers();
    const img::TextContent from = layers.empty() ? tools_->text : *session_->doc().layer(layers.front()).text;
    const std::string name =
        img::nextTextStyleName(session_->doc().textStyles, paragraph_, (paragraph_ ? tr("Style de paragraphe") : tr("Style de caractère")).toStdString());
    session_->editTextStyles([&](img::Document& d) { return img::createTextStyle(d, paragraph_, name, from); },
                             paragraph_ ? tr("Nouveau style de paragraphe") : tr("Nouveau style de caractère"));
    for (int k = 0; k < list_->count(); ++k)
        if (list_->item(k)->data(kNameRole).toString().toStdString() == name) list_->setCurrentRow(k);
    delete_->setEnabled(true);
}

void TextStylesPanel::deleteSelected()
{
    const std::string name = selectedName();
    if (!session_ || name.empty()) return;
    session_->editTextStyles([&](img::Document& d) { return img::deleteTextStyle(d, paragraph_, name); },
                             paragraph_ ? tr("Supprimer le style de paragraphe") : tr("Supprimer le style de caractère"));
}

void TextStylesPanel::editOptions(const std::string& name)
{
    if (!session_) return;
    const img::TextStyles& styles = session_->doc().textStyles;
    img::TextStyle style;
    if (paragraph_ && name.empty()) style = {tr("Style de paragraphe de base").toStdString(), styles.basicParagraph};
    else if (const img::TextStyle* s = img::findTextStyle(styles, paragraph_, name)) style = *s;
    else return; // Aucun : pas d'options
    if (!askOptions(this, paragraph_, style, paragraph_ && name.empty())) return;
    session_->editTextStyles([&](img::Document& d) { return img::setTextStyle(d, paragraph_, name, style); },
                             paragraph_ ? tr("Options de style de paragraphe") : tr("Options de style de caractère"));
}

bool TextStylesPanel::askOptions(QWidget* parent, bool paragraph, img::TextStyle& style, bool basic)
{
    // Les boîtes « Options de style de caractère » (Formats de caractères de base et avancés) et « Options de style de
    // paragraphe » (Retraits et espacement)
    QDialog dlg(parent);
    dlg.setObjectName(QStringLiteral("textStyleOptionsDialog"));
    dlg.setWindowTitle(paragraph ? tr("Options de style de paragraphe") : tr("Options de style de caractère"));
    auto* form = new QFormLayout(&dlg);
    auto* name = new QLineEdit(QString::fromStdString(style.name));
    name->setObjectName(QStringLiteral("styleName"));
    name->setEnabled(!basic);
    form->addRow(tr("Nom du style :"), name);
    img::TextContent& t = style.settings;
    const auto spin = [](double lo, double hi, double value, const QString& suffix, int decimals = 1) {
        auto* b = new QDoubleSpinBox;
        b->setRange(lo, hi);
        b->setDecimals(decimals);
        b->setValue(value);
        b->setSuffix(suffix);
        return b;
    };
    std::function<void()> read;
    if (!paragraph) {
        auto* family = new QFontComboBox;
        family->setObjectName(QStringLiteral("styleFamily"));
        if (!t.family.empty()) family->setCurrentFont(QFont(QString::fromStdString(t.family)));
        auto* fontStyle = new QLineEdit(QString::fromStdString(t.style));
        auto* size = spin(0.01, 1296, t.size, tr(" pt"), 2);
        size->setObjectName(QStringLiteral("styleSize"));
        auto* leading = new QComboBox;
        leading->setEditable(true);
        leading->addItem(tr("(Auto)"));
        if (t.leading > 0) leading->setEditText(QString::number(t.leading) + tr(" pt"));
        auto* tracking = new QDoubleSpinBox;
        tracking->setRange(-1000, 10000);
        tracking->setDecimals(0);
        tracking->setValue(t.tracking);
        auto* vscale = spin(0, 1000, t.vscale, QStringLiteral(" %"));
        auto* hscale = spin(0, 1000, t.hscale, QStringLiteral(" %"));
        auto* shift = spin(-10000, 10000, t.baselineShift, tr(" pt"));
        static const char* const flags[] = {QT_TR_NOOP("Faux gras"),   QT_TR_NOOP("Faux italique"), QT_TR_NOOP("Capitales"), QT_TR_NOOP("Petites capitales"),
                                            QT_TR_NOOP("Exposant"),    QT_TR_NOOP("Indice"),        QT_TR_NOOP("Souligné"),  QT_TR_NOOP("Barré")};
        std::vector<QCheckBox*> boxes;
        auto* grid = new QWidget;
        auto* gl = new QFormLayout(grid);
        gl->setContentsMargins(0, 0, 0, 0);
        for (int k = 0; k < 8; ++k) {
            auto* c = new QCheckBox(tr(flags[k]));
            c->setChecked(t.styles & (1u << k));
            boxes.push_back(c);
            gl->addRow(c);
        }
        form->addRow(tr("Famille de polices :"), family);
        form->addRow(tr("Style de police :"), fontStyle);
        form->addRow(tr("Taille :"), size);
        form->addRow(tr("Interlignage :"), leading);
        form->addRow(tr("Approche :"), tracking);
        form->addRow(tr("Échelle verticale :"), vscale);
        form->addRow(tr("Échelle horizontale :"), hscale);
        form->addRow(tr("Décalage vertical :"), shift);
        form->addRow(grid);
        read = [=, &t] {
            t.family = family->currentFont().family().toStdString();
            t.style = fontStyle->text().toStdString();
            t.size = static_cast<float>(size->value());
            bool ok = false;
            const double lead = QString(leading->currentText()).remove(tr(" pt")).trimmed().toDouble(&ok);
            t.leading = ok && lead > 0 ? static_cast<float>(lead) : 0.f;
            t.tracking = static_cast<int>(tracking->value());
            t.vscale = static_cast<float>(vscale->value());
            t.hscale = static_cast<float>(hscale->value());
            t.baselineShift = static_cast<float>(shift->value());
            t.styles = 0;
            for (int k = 0; k < 8; ++k)
                if (boxes[static_cast<size_t>(k)]->isChecked()) t.styles |= static_cast<uint8_t>(1u << k);
        };
    } else {
        auto* align = new QComboBox;
        align->setObjectName(QStringLiteral("styleAlign"));
        align->addItems({tr("Gauche"), tr("Centre"), tr("Droite")});
        align->setCurrentIndex(static_cast<int>(t.align));
        auto* justify = new QComboBox;
        justify->addItems({tr("Aucune"), tr("Justifier, dernière ligne à gauche"), tr("Justifier, dernière ligne centrée"),
                           tr("Justifier, dernière ligne à droite"), tr("Tout justifier")});
        justify->setCurrentIndex(static_cast<int>(t.justify));
        auto* direction = new QComboBox;
        direction->addItems({tr("Automatique"), tr("De gauche à droite"), tr("De droite à gauche")});
        direction->setCurrentIndex(static_cast<int>(t.direction));
        auto* left = spin(-10000, 10000, t.indentLeft, tr(" pt"));
        auto* right = spin(-10000, 10000, t.indentRight, tr(" pt"));
        auto* first = spin(-10000, 10000, t.indentFirst, tr(" pt"));
        auto* before = spin(-10000, 10000, t.spaceBefore, tr(" pt"));
        auto* after = spin(-10000, 10000, t.spaceAfter, tr(" pt"));
        form->addRow(tr("Alignement :"), align);
        form->addRow(tr("Justification :"), justify);
        form->addRow(tr("Sens :"), direction);
        form->addRow(tr("Retrait de la marge gauche :"), left);
        form->addRow(tr("Retrait de la marge droite :"), right);
        form->addRow(tr("Retrait de première ligne :"), first);
        form->addRow(tr("Espace avant :"), before);
        form->addRow(tr("Espace après :"), after);
        read = [=, &t] {
            t.align = static_cast<img::TextContent::Align>(align->currentIndex());
            t.justify = static_cast<img::TextContent::Justify>(justify->currentIndex());
            t.direction = static_cast<img::ParaStyle::Direction>(direction->currentIndex());
            t.indentLeft = static_cast<float>(left->value());
            t.indentRight = static_cast<float>(right->value());
            t.indentFirst = static_cast<float>(first->value());
            t.spaceBefore = static_cast<float>(before->value());
            t.spaceAfter = static_cast<float>(after->value());
        };
    }
    auto* buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel);
    form->addRow(buttons);
    QObject::connect(buttons, &QDialogButtonBox::accepted, &dlg, &QDialog::accept);
    QObject::connect(buttons, &QDialogButtonBox::rejected, &dlg, &QDialog::reject);
    if (dlg.exec() != QDialog::Accepted) return false;
    read();
    if (!basic) style.name = name->text().trimmed().toStdString();
    return !style.name.empty() || basic;
}

void TextStylesPanel::duplicateSelected()
{
    const std::string name = selectedName();
    if (!session_ || (name.empty() && !paragraph_)) return; // « Aucun » ne se duplique pas
    const QString base = name.empty() ? tr("Style de paragraphe de base") : QString::fromStdString(name);
    std::string made;
    session_->editTextStyles([&](img::Document& d) {
        made = img::duplicateTextStyle(d, paragraph_, name, tr("%1 copie").arg(base).toStdString());
        return !made.empty();
    }, tr("Dupliquer le style"));
    for (int k = 0; k < list_->count(); ++k)
        if (list_->item(k)->data(kNameRole).toString().toStdString() == made) list_->setCurrentRow(k);
}

void TextStylesPanel::fillMenu(QMenu& menu)
{
    const bool picked = session_ && list_->currentItem() && (!selectedName().empty() || paragraph_);
    menu.addAction(tr("Effacer le remplacement"), this, &TextStylesPanel::clearOverride)->setEnabled(clear_->isEnabled());
    menu.addAction(tr("Redéfinir le style"), this, &TextStylesPanel::redefine)->setEnabled(redefine_->isEnabled());
    menu.addSeparator();
    menu.addAction(tr("Nouveau style"), this, &TextStylesPanel::createStyle)->setEnabled(new_->isEnabled());
    menu.addAction(tr("Dupliquer le style"), this, &TextStylesPanel::duplicateSelected)->setEnabled(picked);
    menu.addAction(tr("Supprimer le style"), this, &TextStylesPanel::deleteSelected)->setEnabled(delete_->isEnabled());
    menu.addAction(tr("Options de style…"), this, [this] { editOptions(selectedName()); })->setEnabled(picked);
    // PhotoCraft le montre sans rien faire (son moteur ne sait pas encore quels styles sont inutilisés)
    menu.addAction(tr("Sélectionner tous les styles inutilisés"))->setEnabled(false);
}
