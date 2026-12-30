#include "textstylespanel.h"

#include "core/document.h"
#include "core/textstyles.h"
#include "adjustdialogs.h"
#include "colorpicker.h"
#include "deletekey.h"
#include "icons.h"
#include "psdfiles.h"
#include "session.h"
#include "textrender.h"
#include "toolstate.h"
#include "typefields.h"

#include <QApplication>
#include <QCheckBox>
#include <QComboBox>
#include <QDialog>
#include <QDialogButtonBox>
#include <QDoubleSpinBox>
#include <QFileDialog>
#include <QFileInfo>
#include <QFontComboBox>
#include <QFontDatabase>
#include <QGridLayout>
#include <QHBoxLayout>
#include <QLabel>
#include <QLineEdit>
#include <QItemSelectionModel>
#include <QListWidget>
#include <QMenu>
#include <QMessageBox>
#include <QPointer>
#include <QPushButton>
#include <QScrollArea>
#include <QSettings>
#include <QShortcut>
#include <QSignalBlocker>
#include <QStackedWidget>
#include <QToolButton>
#include <QVBoxLayout>
#include <algorithm>
#include <functional>
#include <tuple>
#include <utility>

namespace {
constexpr int kNameRole = Qt::UserRole + 1;

// Des caractères aux mêmes réglages, quel que soit leur style de caractère, dans des paragraphes de même style ; pour un
// style de paragraphe (paragraph), dans des paragraphes aux mêmes réglages, quel que soit leur style
bool oneLook(const img::TextContent& t, bool paragraph)
{
    std::vector<img::ParaStyle> paras = t.paraStyles();
    if (paragraph)
        for (img::ParaStyle& p : paras) p.paraStyle.clear();
    std::vector<img::CharRun> runs = t.charRuns();
    for (img::CharRun& r : runs) r.style.charStyle.clear();
    return std::ranges::all_of(runs, [&](const img::CharRun& r) { return r.style == runs.front().style; }) &&
           std::ranges::all_of(paras, [&](const img::ParaStyle& p) { return paragraph ? p == paras.front() : p.paraStyle == paras.front().paraStyle; });
}
}

struct TextStylesPanel::Pending {
    img::Document original; // rendu à la fin de l'aperçu
    img::TextStyles styles; // ceux du document, le style ouvert modifié
    bool previewed = false;
};

TextStylesPanel::~TextStylesPanel() = default;

const img::TextStyles& TextStylesPanel::shownStyles() const
{
    return pending_ ? pending_->styles : session_->doc().textStyles;
}

double TextStylesPanel::textPoints() const { return session_ ? img::pointsPerPixel(session_->doc().resolution) : 1; }

TextStylesPanel::TextStylesPanel(ToolState* tools, bool paragraph, QWidget* parent) : QWidget(parent), tools_(tools), paragraph_(paragraph)
{
    auto* layout = new QVBoxLayout(this);
    layout->setContentsMargins(4, 4, 4, 4);
    list_ = new QListWidget;
    list_->setObjectName(paragraph ? QStringLiteral("paragraphStylesList") : QStringLiteral("characterStylesList"));
    list_->setSelectionMode(QAbstractItemView::ExtendedSelection);
    layout->addWidget(list_, 1);
    new DeleteKey(list_, [this](bool press) {
        const bool any = session_ && !selectedNames().empty();
        if (press && any) deleteSelected();
        return any || press;
    });
    connect(list_, &QListWidget::itemClicked, this, [this](QListWidgetItem* item) {
        const auto mods = QApplication::keyboardModifiers();
        // Un calque de texte actif, hors d'une saisie : Maj + clic applique comme un clic, de même Alt + clic sur un style de
        // paragraphe (PhotoCraft #31493) ; sur un style de caractère, Alt + clic ne fait rien (#27583)
        const img::Layer* active = session_ ? session_->doc().activeLayer() : nullptr;
        const bool layer = active && active->text && !(editing_.text && editing_.text()), alt = mods & Qt::AltModifier;
        if ((mods & Qt::ControlModifier) || ((mods & Qt::ShiftModifier) && !layer)) return updateButtons(); // choisir, sans appliquer
        if (alt && layer && !paragraph_) return refresh();
        applyStyle(item->data(kNameRole).toString().toStdString(), alt && !layer);
    });
    connect(list_, &QListWidget::itemDoubleClicked, this, [this](QListWidgetItem* item) { editOptions(item->data(kNameRole).toString().toStdString()); });
    buildOptions();
    if (paragraph) layout->addWidget(options_, 2);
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
    connect(list_, &QListWidget::itemSelectionChanged, this, &TextStylesPanel::updateButtons);
    refresh();
}

void TextStylesPanel::setSession(Session* session)
{
    if (session_ != session && pending_) closeOptions();
    if (session_) disconnect(session_, nullptr, this, nullptr);
    if (session_ != session) list_->clearSelection(); // plusieurs styles choisis le sont dans un seul document
    if (session_ != session) delete rename_;          // le nom en cours de frappe ne va à aucun des deux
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

std::vector<img::TextContent> TextStylesPanel::texts() const
{
    if (const auto edited = editing_.text ? editing_.text() : std::nullopt) return {*edited};
    std::vector<img::TextContent> out;
    for (int i : textLayers()) out.push_back(*session_->doc().layer(i).text);
    return out;
}

// Une saisie sans caractère sélectionné
bool TextStylesPanel::atCaret() const
{
    return editing_.text && editing_.text() && editing_.selected && !editing_.selected();
}

std::string TextStylesPanel::selectedName() const
{
    const QListWidgetItem* item = list_->currentItem();
    return item ? item->data(kNameRole).toString().toStdString() : std::string();
}

std::vector<std::string> TextStylesPanel::selectedNames() const
{
    std::vector<std::string> out;
    for (int k = 0; k < list_->count(); ++k)
        if (list_->item(k)->isSelected())
            if (std::string name = list_->item(k)->data(kNameRole).toString().toStdString(); !name.empty()) out.push_back(std::move(name));
    return out;
}

// Plusieurs styles choisis ne laissent que Supprimer
void TextStylesPanel::updateButtons()
{
    const bool doc = session_ != nullptr, one = list_->selectedItems().size() <= 1;
    clear_->setEnabled(one && overridden_);
    redefine_->setEnabled(one && redefinable_ && (paragraph_ || overridden_)); // PhotoCraft #27586
    new_->setEnabled(doc && one);
    delete_->setEnabled(doc && !selectedNames().empty());
}

void TextStylesPanel::refresh()
{
    const QSignalBlocker block(list_);
    const std::vector<std::string> several = list_->selectedItems().size() > 1 ? selectedNames() : std::vector<std::string>();
    list_->setCurrentRow(-1);
    list_->clearSelection();
    int rows = 0; // les lignes restent les mêmes : Qt ne reconnaît pas un double-clic si son premier clic les refait
    const img::TextStyles empty;
    const img::TextStyles& styles = session_ ? session_->doc().textStyles : empty;
    // Le style du texte visé, s'il est partout le même (sans texte : celui de l'outil Texte)
    const std::vector<img::TextContent> targets = texts();
    std::optional<std::string> used = img::textStyleOf(targets.empty() ? tools_->text : targets.front(), paragraph_);
    for (const img::TextContent& t : targets)
        if (img::textStyleOf(t, paragraph_) != used) used.reset();
    const bool overridden = std::ranges::any_of(targets, [&](const img::TextContent& t) {
        // Les réglages propres aux caractères s'écartent aussi du style de paragraphe, sauf à un simple point d'insertion, où
        // il n'y a rien à effacer (PhotoCraft #31484)
        return img::textStyleOverridden(styles, t, paragraph_) || (paragraph_ && !atCaret() && img::textStyleOverridden(styles, t, false));
    });
    const auto add = [&](const std::string& name, const QString& shown) {
        if (rows == list_->count()) list_->addItem(QString());
        QListWidgetItem* item = list_->item(rows++);
        item->setText(shown + (used == name && overridden ? QStringLiteral("+") : QString()));
        item->setData(kNameRole, QString::fromStdString(name));
        item->setToolTip(name.empty() && !paragraph_ ? tr("Aucun style de caractère")
                                                     : tr("Cliquez pour appliquer, double-cliquez pour les options de style"));
        if (used == name) list_->setCurrentItem(item);
    };
    add(std::string(), paragraph_ ? tr("Style de paragraphe de base") : tr("Aucun"));
    for (const img::TextStyle& s : paragraph_ ? styles.paragraph : styles.character) add(s.name, QString::fromStdString(s.name));
    while (list_->count() > rows) delete list_->takeItem(rows);
    if (std::ranges::any_of(several, [&](const std::string& name) { return img::findTextStyle(styles, paragraph_, name) != nullptr; })) {
        list_->clearSelection();
        for (int k = 0; k < list_->count(); ++k)
            list_->item(k)->setSelected(std::ranges::count(several, list_->item(k)->data(kNameRole).toString().toStdString()) > 0);
    }
    overridden_ = overridden;
    oneStyle_ = used.has_value();
    redefinable_ = session_ && !targets.empty() && used && (paragraph_ || !used->empty());
    updateButtons();
    showOptions();
}

void TextStylesPanel::applyStyle(const std::string& name, bool clear)
{
    // À un simple point d'insertion, un style de caractère n'a rien à changer
    if (!paragraph_ && atCaret()) {
        emit message(tr("Sélectionnez du texte pour appliquer un style de caractère"));
        return refresh();
    }
    if (editing_.apply && editing_.apply(name, clear)) return refresh();
    const std::vector<int> layers = textLayers();
    if (!session_ || layers.empty()) {
        // Sans calque de texte : le style va aux réglages de l'outil Texte (le prochain texte)
        const img::TextStyles empty;
        img::TextContent t = tools_->text; // en points, le style en pixels
        t.scaleLengths(1 / textPoints());
        t = img::withTextStyle(session_ ? session_->doc().textStyles : empty, t, paragraph_, name, clear);
        t.scaleLengths(textPoints());
        tools_->text = t;
        emit toolTextChanged();
        refresh();
        return;
    }
    // Aucun, le style de base ou plusieurs calques à la fois gardent l'ancien nom de l'étape (PhotoCraft #27592, #31558)
    const bool named = !name.empty() && layers.size() == 1;
    session_->editTextStyles([&](img::Document& d) { return img::applyTextStyle(d, paragraph_, name, layers, clear); },
                             paragraph_ ? (named ? tr("Appliquer le style de paragraphe nommé") : tr("Appliquer le style de paragraphe"))
                             : named    ? tr("Appliquer le style de caractère nommé")
                                        : tr("Appliquer le style de caractère"));
    refresh();
}

void TextStylesPanel::clearOverride()
{
    if (editing_.clearOverrides && editing_.clearOverrides()) return refresh();
    const std::vector<int> layers = textLayers();
    if (!session_ || layers.empty()) return;
    session_->editTextStyles([&](img::Document& d) { return img::clearTextOverrides(d, paragraph_, layers); },
                             !paragraph_                       ? tr("Effacer les remplacements de caractères")
                             : inNamedParagraphStyles(layers) ? tr("Effacer les remplacements de paragraphe")
                                                              : tr("Effacer le remplacement"));
}

// Un seul calque, dont chaque paragraphe a un style nommé
bool TextStylesPanel::inNamedParagraphStyles(const std::vector<int>& layers) const
{
    if (layers.size() != 1) return false;
    const std::vector<img::ParaStyle> all = session_->doc().layer(layers.front()).text->paraStyles();
    return std::ranges::none_of(all, [](const img::ParaStyle& p) { return p.paraStyle.empty(); });
}

void TextStylesPanel::redefine()
{
    const std::vector<img::TextContent> targets = texts();
    if (!session_ || targets.empty()) return;
    const img::TextContent& t = targets.front();
    const std::string name = paragraph_ ? t.paraStyle : t.charStyle;
    // Hors d'une saisie, deux étapes : le texte lâche ses remplacements, puis le style les prend (PhotoCraft #27592). En
    // paragraphe, seulement pour le calque actif, aux styles tous nommés (#31558)
    const std::vector<int> layers = textLayers();
    if (!layers.empty() && !t.text.empty() && !(editing_.text && editing_.text()) &&
        (!paragraph_ || (layers.front() == session_->doc().activeOrNone() && inNamedParagraphStyles(layers)))) {
        const int layer = layers.front();
        const img::TextStyles& styles = session_->doc().textStyles;
        const std::vector<img::CharRun> runs = t.charRuns();
        const img::TextContent bare = paragraph_ ? img::withoutTextOverrides(styles, t, true)
                                                 : img::withoutTextOverrides(styles, t, false, 0, runs.size() > 1 ? runs[1].start : t.text.size());
        const auto put = [layer](img::Document& d, const img::TextContent& text) { d.layer(layer).text = std::make_shared<const img::TextContent>(text); };
        img::Document probe = session_->doc();
        if (bare != t && img::redefineTextStyle(probe, paragraph_, name, t)) {
            session_->editTextStyles([&](img::Document& d) { return put(d, bare), true; },
                                     paragraph_ ? tr("Effacer les remplacements de paragraphe") : tr("Effacer les remplacements de caractères"));
            // Le texte d'avant : ce que le style ne prend pas reste sur lui
            session_->editTextStyles([&](img::Document& d) { return put(d, t), img::redefineTextStyle(d, paragraph_, name, t); },
                                     paragraph_ ? tr("Modifier le style de paragraphe nommé") : tr("Modifier le style de caractère nommé"));
            return;
        }
    }
    session_->editTextStyles([&](img::Document& d) { return img::redefineTextStyle(d, paragraph_, name, t); },
                             paragraph_ ? tr("Redéfinir le style de paragraphe") : tr("Redéfinir le style de caractère"));
}

void TextStylesPanel::createStyle()
{
    if (!session_) return;
    // D'après le texte en saisie ; sinon, un style qui ne fixe encore rien, même si un calque de texte est choisi (PhotoCraft
    // #27572, #31487)
    const bool edited = editing_.text && editing_.text();
    const std::vector<img::TextContent> targets = edited ? texts() : std::vector<img::TextContent>{};
    const std::optional<img::TextContent> from = targets.empty() ? std::nullopt : std::optional(targets.front());
    // Des caractères sélectionnés d'un même aspect prennent le nouveau style, sans changer (PhotoCraft #27573)
    // Un style de paragraphe : quand tout le texte est sélectionné (#31488)
    const bool apply = from && !atCaret() && editing_.apply && (!paragraph_ || (editing_.whole && editing_.whole())) && oneLook(*from, paragraph_);
    const std::string name =
        img::nextTextStyleName(session_->doc().textStyles, paragraph_, (paragraph_ ? tr("Style de paragraphe") : tr("Style de caractère")).toStdString());
    const auto create = [&](img::Document& d) { return img::createTextStyle(d, paragraph_, name, from); };
    session_->editTextStyleList(create); // la liste seule change : pas d'étape (PhotoCraft #27593, #31560)
    if (apply) editing_.apply(name, false), refresh();
    for (int k = 0; k < list_->count(); ++k)
        if (list_->item(k)->data(kNameRole).toString().toStdString() == name) list_->setCurrentRow(k, QItemSelectionModel::ClearAndSelect);
    delete_->setEnabled(true);
    if (paragraph_) editOptions(name); // un style de caractère n'ouvre pas sa boîte (PhotoCraft #28050)
}

void TextStylesPanel::renameSelected()
{
    const std::string was = selectedName();
    if (!session_ || was.empty()) return;
    delete rename_;
    QListWidgetItem* item = list_->currentItem();
    list_->scrollToItem(item);
    rename_ = new QLineEdit(QString::fromStdString(was), list_->viewport()); // sans le « + » d'un remplacement
    rename_->setObjectName(QStringLiteral("styleRename"));
    rename_->setGeometry(list_->visualItemRect(item));
    rename_->selectAll();
    rename_->show();
    rename_->setFocus();
    auto* escape = new QShortcut(QKeySequence::Cancel, rename_, nullptr, nullptr, Qt::WidgetShortcut);
    const auto close = [this, edit = rename_] {
        if (!edit) return;
        edit->blockSignals(true); // le retour du focus à la liste ne valide pas
        edit->hide();
        edit->deleteLater();
        if (rename_ == edit) rename_ = nullptr;
        list_->setFocus();
    };
    connect(escape, &QShortcut::activated, this, close);
    // Entrée, ou un clic ailleurs. Vide ou inchangé : rien ; la liste seule change, pas d'étape
    connect(rename_, &QLineEdit::editingFinished, this, [this, close, was, edit = rename_] {
        const std::string name = edit->text().trimmed().toStdString();
        close();
        const img::TextStyle* found = session_ ? img::findTextStyle(session_->doc().textStyles, paragraph_, was) : nullptr;
        if (!found || name.empty() || name == was) return;
        if (img::findTextStyle(session_->doc().textStyles, paragraph_, name)) {
            emit message(tr("Un autre style de caractère s'appelle déjà « %1 ».").arg(QString::fromStdString(name)));
            return;
        }
        img::TextStyle style = *found;
        style.name = name;
        session_->editTextStyleList([&](img::Document& d) { return img::setTextStyle(d, paragraph_, was, style); });
    });
}

void TextStylesPanel::deleteSelected()
{
    const std::vector<std::string> names = selectedNames();
    if (!session_ || names.empty()) return;
    // Il demande d'abord, chaque panneau avec son « Ne plus afficher » (PhotoCraft #27579, #31491)
    const QString skipKey = paragraph_ ? QStringLiteral("dialogs/paragraphStyleDeleteSkip") : QStringLiteral("dialogs/characterStyleDeleteSkip");
    if (!QSettings().value(skipKey).toBool()) {
        const QString one = QString::fromStdString(names.front());
        const QString question = paragraph_ ? (names.size() > 1 ? tr("Supprimer les styles de paragraphes sélectionnés ?") : tr("Supprimer le style de paragraphe « %1 » ?").arg(one))
                                            : (names.size() > 1 ? tr("Supprimer les styles de caractères sélectionnés ?") : tr("Supprimer le style de caractère « %1 » ?").arg(one));
        QMessageBox box(QMessageBox::Warning, paragraph_ ? tr("Styles de paragraphes") : tr("Styles de caractères"), question, QMessageBox::Yes | QMessageBox::No, this);
        box.setObjectName(paragraph_ ? QStringLiteral("paragraphStyleDelete") : QStringLiteral("characterStyleDelete"));
        box.button(QMessageBox::Yes)->setText(tr("Oui"));
        box.button(QMessageBox::No)->setText(tr("Non"));
        box.setDefaultButton(QMessageBox::Yes);
        auto* skip = new QCheckBox(tr("Ne plus afficher"));
        box.setCheckBox(skip);
        const QPointer<Session> asked = session_;
        if (box.exec() != QMessageBox::Yes || !asked || asked != session_) return;
        if (skip->isChecked()) QSettings().setValue(skipKey, true); // avec Oui seulement
    }
    const auto remove = [&](img::Document& d) {
        bool any = false;
        for (const std::string& name : names) any |= img::findTextStyle(d.textStyles, paragraph_, name) && img::deleteTextStyle(d, paragraph_, name);
        return any;
    };
    if (!paragraph_) {
        session_->editTextStyleList(remove);
    } else if (std::ranges::any_of(names, [&](const std::string& name) { return styleUsed(name, false); })) {
        // Utilisé, il part aussi de l'état d'avant : Annuler ne le rend pas (PhotoCraft #31560)
        if (session_->editTextStyleList(remove)) session_->commit(tr("Appliquer le style de paragraphe nommé"));
    } else {
        session_->editTextStyles(remove, tr("Supprimer le style de paragraphe"));
    }
}

void TextStylesPanel::loadStyles()
{
    if (!session_) return;
    const QString path = QFileDialog::getOpenFileName(this, tr("Charger"), {}, tr("Documents PSD et PSB (*.psd *.psb)"));
    if (!path.isEmpty()) loadStylesFrom(path);
}

TextStylesPanel::Duplicates TextStylesPanel::askDuplicates(QWidget* parent, const QString& title, const QString& text, int fresh, const QString& effect)
{
    QMessageBox box(QMessageBox::Question, title, text, QMessageBox::NoButton, parent);
    box.setObjectName(QStringLiteral("characterStylesDuplicates"));
    box.setInformativeText(tr("%n style(s) nouveau(x) sera (seront) ajouté(s).", nullptr, fresh) + QLatin1Char('\n') + effect);
    const auto* take = box.addButton(tr("Remplacer"), QMessageBox::AcceptRole);
    const auto* skip = box.addButton(tr("Ignorer"), QMessageBox::NoRole);
    box.addButton(tr("Annuler"), QMessageBox::RejectRole);
    box.setDefaultButton(qobject_cast<QPushButton*>(box.buttons().front()));
    box.exec();
    return box.clickedButton() == take ? Duplicates::Replace : box.clickedButton() == skip ? Duplicates::Skip : Duplicates::Cancel;
}

bool TextStylesPanel::replaceStyles(Session& session, bool paragraph, const std::vector<img::TextStyle>& with, const QString& label)
{
    return session.editTextStyles([&](img::Document& d) {
        const img::TextStyles before = d.textStyles;
        for (const img::TextStyle& style : with) img::setTextStyle(d, paragraph, style.name, style);
        return !(d.textStyles == before);
    }, label);
}

// Les noms nouveaux s'ajoutent hors de l'historique, comme les styles par défaut ; pour ceux que le document a déjà,
// Remplacer (le choix par défaut, une étape : le texte qui les utilise suit), Ignorer ou Annuler (PhotoCraft #27577)
void TextStylesPanel::loadStylesFrom(const QString& path)
{
    const QPointer<Session> s = session_;
    if (!s) return;
    img::Document file(1, 1);
    QString error;
    QApplication::setOverrideCursor(Qt::WaitCursor);
    const bool read = psdfiles::read(path, file, error);
    QApplication::restoreOverrideCursor();
    const QString title = paragraph_ ? tr("Charger les styles de paragraphe") : tr("Charger les styles de caractères");
    std::vector<img::TextStyle> found = paragraph_ ? file.textStyles.paragraph : file.textStyles.character;
    // Tout document a son Style de paragraphe de base : celui du fichier ne compte pas (PhotoCraft #31490)
    if (paragraph_) std::erase_if(found, [](const img::TextStyle& style) { return style.name.empty() || style.name == "Basic Paragraph"; });
    if (!read || found.empty()) {
        const QString name = QFileInfo(path).fileName();
        QMessageBox::warning(this, title,
                             read ? (paragraph_ ? tr("Aucun style de paragraphe chargé : « %1 » n'en contient pas.")
                                                 : tr("Aucun style de caractère chargé : « %1 » n'en contient pas.")).arg(name)
                                  : (paragraph_ ? tr("Aucun style de paragraphe chargé : « %1 » n'a pas pu être lu comme un fichier PSD ou PSB. %2")
                                                 : tr("Aucun style de caractère chargé : « %1 » n'a pas pu être lu comme un fichier PSD ou PSB. %2")).arg(name, error));
        return;
    }
    img::TextStyles fresh;
    std::vector<img::TextStyle>& added = paragraph_ ? fresh.paragraph : fresh.character;
    std::vector<img::TextStyle> known;
    for (const img::TextStyle& style : found) (img::findTextStyle(s->doc().textStyles, paragraph_, style.name) ? known : added).push_back(style);
    bool replace = false;
    if (!known.empty()) {
        const Duplicates choice = askDuplicates(this, title, tr("%n style(s) de ce fichier existe(nt) déjà sous ce nom dans le document.", nullptr, static_cast<int>(known.size())),
                                                static_cast<int>(added.size()), tr("Remplacer donne aux styles du document les réglages du fichier. Ignorer les laisse comme ils sont."));
        if (!s || choice == Duplicates::Cancel) return;
        replace = choice == Duplicates::Replace;
    }
    if (replace)
        s->editTextStyles([&](img::Document& d) {
            const img::TextStyles before = d.textStyles;
            for (const img::TextStyle& style : known) img::setTextStyle(d, paragraph_, style.name, style);
            img::addMissingTextStyles(d.textStyles, fresh);
            return !(d.textStyles == before);
        }, title);
    else if (!added.empty()) s->loadTextStyles(fresh);
    const int loaded = static_cast<int>(added.size() + (replace ? known.size() : 0));
    emit message(paragraph_ ? tr("%n style(s) de paragraphe chargé(s).", nullptr, loaded) : tr("%n style(s) de caractères chargé(s).", nullptr, loaded));
}

bool TextStylesPanel::styleUsed(const std::string& name, bool active) const
{
    const auto uses = [&](const img::TextContent& t) {
        if (paragraph_) return std::ranges::any_of(t.paraStyles(), [&](const img::ParaStyle& p) { return p.paraStyle == name; });
        return std::ranges::any_of(t.charRuns(), [&](const img::CharRun& r) { return r.style.charStyle == name; });
    };
    if (const auto edited = editing_.text ? editing_.text() : std::nullopt; edited && uses(*edited)) return true;
    const img::Document& d = session_->doc();
    if (active) return d.activeLayer() && d.activeLayer()->text && uses(*d.activeLayer()->text);
    return std::ranges::any_of(d.layers(), [&](const img::Layer& l) { return l.text && uses(*l.text); });
}

void TextStylesPanel::editOptions(const std::string& name)
{
    if (!session_ || (name.empty() && !paragraph_)) return; // Aucun : pas d'options
    if (pending_) return;
    open_ = name;
    if (!paragraph_) {
        if (!img::findTextStyle(session_->doc().textStyles, false, name)) return open_.reset();
        pending_ = std::make_unique<Pending>(Pending{session_->doc(), session_->doc().textStyles});
        name_->setText(QString::fromStdString(name));
        pageList_->setCurrentRow(0);
        const QSignalBlocker b(preview_);
        preview_->setChecked(true); // à chaque ouverture
    }
    showOptions();
}

void TextStylesPanel::closeOptions()
{
    endDialog();
    open_.reset();
    showOptions();
}

// Le style ouvert, changé en une étape d'annulation
void TextStylesPanel::changeOptions(const std::function<void(img::TextStyle&)>& change)
{
    if (filling_ || !session_ || !open_) return;
    if (pending_) {
        const auto style = std::ranges::find(pending_->styles.character, *open_, &img::TextStyle::name);
        if (style == pending_->styles.character.end()) return;
        const img::TextStyle before = *style;
        change(*style);
        style->name = before.name; // le nom se lit dans son champ, à OK
        showOptions();
        if (!(*style == before)) showPreview();
        return;
    }
    const img::TextStyles& styles = session_->doc().textStyles;
    const img::TextStyle* found = open_->empty() ? &styles.basic : img::findTextStyle(styles, paragraph_, *open_);
    if (!found) return;
    img::TextStyle style = *found;
    change(style);
    if (style == *found) return showOptions();
    const std::string was = std::exchange(*open_, open_->empty() ? std::string() : style.name);
    const auto set = [&](img::Document& d) { return img::setTextStyle(d, paragraph_, was, style); };
    // Un style seulement renommé, ou un style de caractère qu'aucun texte n'utilise, ne fait pas d'étape (PhotoCraft #27593, #31560)
    img::TextStyle renamed = *found;
    renamed.name = style.name;
    const bool listOnly = renamed == style || (!paragraph_ && !styleUsed(was, false));
    const bool done = listOnly ? session_->editTextStyleList(set)
                               : session_->editTextStyles(set, !was.empty() && styleUsed(was, true)
                                                                    ? paragraph_ ? tr("Modifier le style de paragraphe nommé") : tr("Modifier le style de caractère nommé")
                                                                    : tr("Options de style"));
    if (!done) *open_ = was;
    showOptions();
}

void TextStylesPanel::showOptions()
{
    const img::TextStyles empty;
    const img::TextStyles& styles = session_ ? shownStyles() : empty;
    if (open_ && (!session_ || (!open_->empty() && !img::findTextStyle(styles, paragraph_, *open_)))) open_.reset();
    options_->setVisible(open_.has_value());
    if (!open_) return;
    filling_ = true;
    if (!pending_) name_->setText(open_->empty() ? tr("Style de paragraphe de base") : QString::fromStdString(*open_));
    name_->setEnabled(!open_->empty());
    for (const auto& fill : fillRows_) fill();
    filling_ = false;
}

void TextStylesPanel::showPreview()
{
    if (!pending_ || !session_ || (editing_.text && editing_.text())) return; // la saisie en cours garde son calque
    const img::TextStyle* now = img::findTextStyle(pending_->styles, false, *open_);
    const img::TextStyle* was = img::findTextStyle(pending_->original.textStyles, false, *open_);
    const bool shows = preview_->isChecked() && now && was && !(*now == *was);
    if (!shows && !pending_->previewed) return;
    pending_->previewed = shows;
    session_->previewTextStyles(pending_->original, shows ? [this, style = *now](img::Document& d) { return img::setTextStyle(d, false, *open_, style); }
                                                          : std::function<bool(img::Document&)>());
}

void TextStylesPanel::endDialog()
{
    if (!pending_) return;
    const std::unique_ptr<Pending> done = std::move(pending_);
    if (done->previewed) session_->previewTextStyles(done->original, {});
}

void TextStylesPanel::acceptDialog()
{
    if (!pending_ || !open_) return;
    const std::string text = name_->text().trimmed().toStdString();
    const bool renamed = text != *open_ && name_->text().toStdString() != *open_;
    // Un nom vide, ou celui d'un autre style de caractère, est refusé avec un message (PhotoCraft #28056)
    if (renamed && (text.empty() || img::findTextStyle(pending_->original.textStyles, false, text))) {
        const QString why = text.empty() ? tr("Le style doit avoir un nom.") : tr("Un autre style de caractère s'appelle déjà « %1 ».").arg(QString::fromStdString(text));
        QMessageBox::warning(dialog_, dialog_->windowTitle(), why);
        return;
    }
    img::TextStyle style = *img::findTextStyle(pending_->styles, false, *open_);
    if (renamed) style.name = text;
    endDialog();
    changeOptions([&](img::TextStyle& s) { s = style; }); // tout en une étape
    closeOptions();
}

// Options d'un style de caractère : trois pages, Aperçu en bas à gauche, OK et Annuler (PhotoCraft #28050, #28051)
QWidget* TextStylesPanel::buildDialog(const std::vector<QGridLayout*>& pages)
{
    dialog_ = new QDialog(this);
    dialog_->setObjectName(QStringLiteral("characterStyleOptions"));
    dialog_->setWindowTitle(tr("Options de style de caractère"));
    dialog_->setModal(true);
    dialog_->resize(760, 540);
    auto* all = new QHBoxLayout(dialog_);
    auto* left = new QVBoxLayout;
    all->addLayout(left, 1);
    auto* named = new QHBoxLayout;
    named->addWidget(new QLabel(tr("Nom du style :")));
    named->addWidget(name_, 1);
    left->addLayout(named);
    auto* middle = new QHBoxLayout;
    left->addLayout(middle, 1);
    pageList_ = new QListWidget;
    pageList_->setObjectName(QStringLiteral("stylePages"));
    pageList_->setMaximumWidth(230);
    middle->addWidget(pageList_);
    auto* stack = new QStackedWidget;
    middle->addWidget(stack, 1);
    const QStringList titles{tr("Formats de caractères de base"), tr("Formats de caractères avancés"), tr("Fonctions OpenType")};
    for (int i = 0; i < titles.size(); ++i) {
        pageList_->addItem(titles[i]);
        auto* page = new QWidget;
        auto* column = new QVBoxLayout(page);
        auto* title = new QLabel(titles[i]);
        QFont bold = title->font();
        bold.setBold(true);
        title->setFont(bold);
        column->addWidget(title);
        column->addLayout(pages[static_cast<size_t>(i)]);
        column->addStretch(1);
        auto* scroll = new QScrollArea;
        scroll->setWidgetResizable(true);
        scroll->setFrameShape(QFrame::NoFrame);
        scroll->setWidget(page);
        stack->addWidget(scroll);
    }
    connect(pageList_, &QListWidget::currentRowChanged, stack, &QStackedWidget::setCurrentIndex);
    preview_ = new QCheckBox(tr("Aperçu"));
    preview_->setObjectName(QStringLiteral("stylePreview"));
    connect(preview_, &QCheckBox::toggled, this, &TextStylesPanel::showPreview);
    left->addWidget(preview_);
    auto* buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel, Qt::Vertical);
    all->addWidget(buttons, 0, Qt::AlignTop);
    connect(buttons, &QDialogButtonBox::accepted, this, &TextStylesPanel::acceptDialog);
    connect(dialog_, &QDialog::rejected, this, &TextStylesPanel::closeOptions);
    // Alt : Annuler devient Réinitialiser, les options telles qu'à l'ouverture
    bindResetButton(dialog_, buttons->button(QDialogButtonBox::Cancel), [this] {
        if (!pending_) return;
        pending_->styles = pending_->original.textStyles;
        name_->setText(QString::fromStdString(*open_));
        showOptions();
        showPreview();
    });
    return dialog_;
}

// Une ligne par réglage : la case dit si le style le fixe ; décochée, la valeur héritée est montrée grisée (PhotoCraft,
// TextStyleOptions). Chaque changement est appliqué tout de suite.
void TextStylesPanel::buildOptions()
{
    using C = img::CharPatch;
    using P = img::ParaPatch;
    name_ = new QLineEdit;
    name_->setObjectName(QStringLiteral("styleName"));
    QScrollArea* scroll = nullptr;
    QWidget* page = nullptr;
    QGridLayout* grid = nullptr;
    std::vector<QGridLayout*> pages; // d'un style de caractère : base, avancés et OpenType
    if (!paragraph_) {
        for (int i = 0; i < 3; ++i) {
            pages.push_back(new QGridLayout);
            pages.back()->setColumnStretch(2, 1);
        }
        options_ = buildDialog(pages);
        grid = pages[0];
    } else {
        scroll = new QScrollArea;
        options_ = scroll;
        scroll->setObjectName(QStringLiteral("textStyleOptions"));
        scroll->setWidgetResizable(true);
        scroll->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff); // les champs se resserrent avec le panneau
        scroll->setFrameShape(QFrame::NoFrame);
        page = new QWidget;
        grid = new QGridLayout(page);
        grid->setContentsMargins(0, 4, 0, 4);
        grid->setColumnStretch(2, 1);
        auto* title = new QLabel(tr("Options de style"));
        auto* close = new QToolButton;
        close->setObjectName(QStringLiteral("styleOptionsClose"));
        close->setIcon(icons::get(QStringLiteral("x")));
        close->setToolTip(tr("Fermer"));
        close->setAutoRaise(true);
        connect(close, &QToolButton::clicked, this, &TextStylesPanel::closeOptions);
        grid->addWidget(title, 0, 0, 1, 2);
        grid->addWidget(close, 0, 2, Qt::AlignRight);
        grid->addWidget(new QLabel(tr("Nom du style :")), 1, 0, 1, 2);
        grid->addWidget(name_, 1, 2);
        connect(name_, &QLineEdit::editingFinished, this, [this] {
            const std::string text = name_->text().trimmed().toStdString();
            changeOptions([&](img::TextStyle& s) {
                if (!text.empty() && !s.name.empty()) s.name = text;
            });
        });
    }

    const auto style = [this]() -> const img::TextStyle& {
        const img::TextStyles& all = shownStyles();
        const img::TextStyle* s = open_->empty() ? nullptr : img::findTextStyle(all, paragraph_, *open_);
        return s ? *s : all.basic;
    };
    const auto chars = [this] {
        const img::TextStyles& all = shownStyles();
        return paragraph_ ? img::resolvedCharacter(all, *open_, {}) : img::resolvedCharacter(all, {}, *open_);
    };
    const auto paras = [this] { return img::resolvedParagraph(shownStyles(), *open_); };
    int row = 2;
    // has : le style fixe-t-il ce réglage ; include : l'y mettre avec sa valeur héritée, ou l'en retirer
    const auto line = [&](const QString& label, const char* key, QWidget* field, std::function<bool(const img::TextStyle&)> has,
                          std::function<void(img::TextStyle&, bool)> include, std::function<void()> fill) {
        auto* check = new QCheckBox;
        check->setObjectName(QStringLiteral("include") + QLatin1String(key));
        QString bare = label;
        if (bare.endsWith(QStringLiteral(" :"))) bare.chop(2);
        else if (bare.endsWith(QLatin1Char(':'))) bare.chop(1);
        check->setAccessibleName(tr("Inclure %1").arg(bare));
        check->setToolTip(check->accessibleName());
        field->setMinimumWidth(48);
        field->setObjectName(QStringLiteral("style") + QLatin1String(key));
        grid->addWidget(check, row, 0);
        const auto* named = qobject_cast<QCheckBox*>(field);
        if (named && !named->text().isEmpty()) { // une case qui porte son nom prend les deux colonnes
            grid->addWidget(field, row++, 1, 1, 2);
        } else {
            grid->addWidget(new QLabel(label), row, 1);
            grid->addWidget(field, row++, 2);
        }
        connect(check, &QCheckBox::clicked, this, [this, include](bool on) { changeOptions([&](img::TextStyle& s) { include(s, on); }); });
        fillRows_.push_back([=] {
            const bool on = has(style());
            const QSignalBlocker b1(check), b2(field);
            check->setChecked(on);
            field->setEnabled(on);
            fill();
        });
    };
    const auto character = [&](const QString& label, const char* key, QWidget* field, C part, std::function<void()> fill) {
        const auto has = [part](const img::TextStyle& s) { return (s.chars.fields & part.fields & ~uint32_t{C::FontStyle}) || (s.chars.styles & part.styles) || (s.chars.openType & part.openType); };
        line(label, key, field, has, [part, chars](img::TextStyle& s, bool on) {
            if (!on) return s.chars.remove(part);
            C more = part;
            if (more.fields & C::Family) more.fields = C::Family; // la police choisie, pas son style
            more.value = chars();
            s.chars.add(more);
        }, std::move(fill));
    };
    const auto setChars = [this](uint32_t fields, const std::function<void(img::CharStyle&)>& set) {
        changeOptions([&](img::TextStyle& s) {
            C p;
            p.fields = fields;
            p.value = s.chars.value;
            set(p.value);
            s.chars.add(p);
        });
    };
    const auto spin = [this](double low, double high, bool length) {
        auto* b = new QDoubleSpinBox;
        b->setKeyboardTracking(false);
        b->setRange(low, high);
        b->setDecimals(length ? 2 : 0);
        return b;
    };
    // Une longueur : montrée dans l'unité du texte, bornes en points
    const auto showLength = [this](QDoubleSpinBox* b, double low, double high, double length) {
        const auto& units = tools_->textUnits;
        b->setDecimals(units.kind == 0 ? 2 : 3);
        b->setRange(low * units.scale(), high * units.scale());
        b->setSuffix(units.suffix());
        b->setValue(length * textPoints() * units.scale());
    };
    const auto length = [this](const QDoubleSpinBox* b) { return static_cast<float>(b->value() / tools_->textUnits.scale() / textPoints()); };

    auto* font = new QWidget;
    auto* fontBox = new QHBoxLayout(font);
    fontBox->setContentsMargins(0, 0, 0, 0);
    auto* family = new TypeFields::FamilyBox;
    family->setObjectName(QStringLiteral("styleFamily"));
    auto* face = new QComboBox;
    face->setObjectName(QStringLiteral("styleFace"));
    fontBox->addWidget(family, 3);
    fontBox->addWidget(face, 2);
    TypeFields::watchFamily(family, [this] { showOptions(); }, [](const QString&) {});
    connect(family, &QFontComboBox::activated, this, [=](int i) {
        if (i >= 0) setChars(C::Family, [&](img::CharStyle& c) { c.family = family->itemText(i).toStdString(); });
    });
    family->facePicked = [=, this](const QString& name, const QString& style) {
        setChars(C::Family | C::FontStyle, [&](img::CharStyle& c) { c.family = name.toStdString(), c.style = style.toStdString(); });
        showOptions();
    };
    connect(face, &QComboBox::activated, this, [=] { setChars(C::FontStyle, [&](img::CharStyle& c) { c.style = face->currentText().toStdString(); }); });
    character(tr("Police :"), "Font", font, {.fields = C::Family | C::FontStyle}, [=] {
        const QSignalBlocker b1(family), b2(face);
        const img::CharStyle c = chars();
        const QString name = c.family.empty() ? textFont(c, img::TextContent::AntiAlias::Sharp, false).family() : QString::fromStdString(c.family);
        family->setCurrentFont(QFont(name));
        face->clear();
        face->addItems(QFontDatabase::styles(name));
        if (!face->count()) face->addItem(QStringLiteral("Regular"));
        face->setCurrentIndex(std::max(0, face->findText(c.style.empty() ? QStringLiteral("Regular") : QString::fromStdString(c.style))));
    });

    auto* size = spin(0.1, 1296, true);
    connect(size, &QDoubleSpinBox::valueChanged, this, [=] { setChars(C::Size, [&](img::CharStyle& c) { c.size = length(size); }); });
    character(tr("Taille :"), "Size", size, {.fields = C::Size}, [=] { showLength(size, 0.1, 1296, chars().size); });

    auto* leading = new QComboBox;
    leading->setEditable(true);
    leading->setInsertPolicy(QComboBox::NoInsert);
    leading->addItem(tr("(Auto)"));
    const auto readLeading = [=, this] {
        const double v = tools_->textUnits.readLength(leading).value_or(0.);
        setChars(C::Leading, [&](img::CharStyle& c) { c.leading = v > 0 ? static_cast<float>(std::clamp(v, 0.1, 5000.0) / textPoints()) : 0.f; });
    };
    connect(leading, &QComboBox::activated, this, readLeading);
    connect(leading->lineEdit(), &QLineEdit::editingFinished, this, [=, this] {
        if (!filling_ && leading->currentText() != leading->property("shown").toString()) readLeading();
    });
    character(tr("Interlignage :"), "Leading", leading, {.fields = C::Leading}, [=, this] {
        const float v = chars().leading;
        tools_->textUnits.choices(leading, 1, 5000);
        const QString shown = v > 0 ? tools_->textUnits.format(v * textPoints()) : tr("(Auto)");
        leading->setProperty("shown", shown);
        leading->setEditText(shown);
    });

    // Crénage, casse, position et alignement romain : d'un style de caractère seulement, comme Photoshop (PhotoCraft #28052)
    if (!paragraph_) {
        auto* kerning = new QComboBox;
        kerning->setEditable(true);
        kerning->setInsertPolicy(QComboBox::NoInsert);
        kerning->addItems({tr("Métrique"), tr("Optique")});
        const auto shownKerning = [=] {
            const img::CharStyle c = chars();
            return c.kern != 0 || c.kerning == img::CharStyle::Kerning::Zero ? QString::number(c.kern) : kerning->itemText(static_cast<int>(c.kerning));
        };
        // Métrique et Optique écrivent aussi un nombre nul : celui du style de paragraphe ne s'y ajoute pas
        const auto readKerning = [=, this] {
            const QString text = kerning->currentText().trimmed();
            bool number = false;
            const double v = QLocale().toDouble(text, &number);
            const int named = kerning->findText(text, Qt::MatchFixedString);
            if ((!number && named < 0) || text == shownKerning()) return kerning->setEditText(shownKerning());
            setChars(C::Kern, [&](img::CharStyle& c) {
                c.kern = number ? static_cast<int>(std::lround(std::clamp(v, -1000., 10000.))) : 0;
                c.kerning = number ? img::CharStyle::Kerning::Zero : static_cast<img::CharStyle::Kerning>(named);
            });
        };
        connect(kerning, &QComboBox::activated, this, readKerning);
        connect(kerning->lineEdit(), &QLineEdit::editingFinished, this, [=, this] {
            if (!filling_) readKerning();
        });
        character(tr("Crénage :"), "Kerning", kerning, {.fields = C::Kern}, [=] {
            const int named = kerning->findText(shownKerning());
            kerning->setCurrentIndex(named);
            kerning->setEditText(shownKerning());
        });
    }

    auto* tracking = spin(-1000, 10000, false);
    connect(tracking, &QDoubleSpinBox::valueChanged, this, [=](double v) { setChars(C::Tracking, [&](img::CharStyle& c) { c.tracking = static_cast<int>(v); }); });
    character(tr("Approche :"), "Tracking", tracking, {.fields = C::Tracking}, [=] { tracking->setValue(chars().tracking); });

    auto* tsume = spin(0, 100, false);
    tsume->setSuffix(QStringLiteral(" %"));
    connect(tsume, &QDoubleSpinBox::valueChanged, this, [=](double v) { setChars(C::Tsume, [&](img::CharStyle& c) { c.tsume = static_cast<float>(v / 100); }); });
    character(tr("Tsume :"), "Tsume", tsume, {.fields = C::Tsume}, [=] { tsume->setValue(std::round(chars().tsume * 100)); });

    if (!paragraph_) {
        // Le premier choix, Normal, éteint les deux autres
        const auto choice = [&](const QString& label, const char* key, const QStringList& names, uint8_t first, uint8_t second) {
            auto* box = new QComboBox;
            box->addItems(names);
            const uint8_t both = first | second;
            connect(box, &QComboBox::activated, this, [=, this](int i) {
                changeOptions([&](img::TextStyle& s) {
                    C p;
                    p.styles = both;
                    p.value.styles = i == 1 ? first : i == 2 ? second : 0;
                    s.chars.add(p);
                });
            });
            character(label, key, box, {.styles = both}, [=] {
                const uint8_t on = chars().styles;
                box->setCurrentIndex(on & first ? 1 : on & second ? 2 : 0);
            });
        };
        choice(tr("Casse :"), "Case", {tr("Normale"), tr("Tout en capitales"), tr("Petites capitales")}, img::CharStyle::AllCaps, img::CharStyle::SmallCaps);
        choice(tr("Position :"), "Position", {tr("Normale"), tr("Exposant"), tr("Indice")}, img::CharStyle::Superscript, img::CharStyle::Subscript);
        grid = pages[1];
    }
    auto* shift = spin(-1296, 1296, true);
    connect(shift, &QDoubleSpinBox::valueChanged, this, [=] { setChars(C::Shift, [&](img::CharStyle& c) { c.baselineShift = length(shift); }); });
    character(tr("Décalage vertical :"), "Shift", shift, {.fields = C::Shift}, [=] { showLength(shift, -1296, 1296, chars().baselineShift); });

    if (!paragraph_) grid = pages[0];
    auto* swatch = new QPushButton;
    swatch->setAutoDefault(false);
    swatch->setFixedSize(44, 18);
    const auto shownColor = [chars] {
        const auto c = chars().color;
        return QColor::fromRgbF(c[0], c[1], c[2]);
    };
    connect(swatch, &QPushButton::clicked, this, [=, this] {
        const QColor c = ColorPickerDialog::getColor(shownColor(), options_->window(), tr("Sélecteur de couleurs (couleur du texte)"), true);
        if (!c.isValid() || c == shownColor()) return; // la même couleur garde ses valeurs exactes
        setChars(C::Color, [&](img::CharStyle& s) {
            s.color = {static_cast<float>(c.redF()), static_cast<float>(c.greenF()), static_cast<float>(c.blueF())};
            s.inks.reset();
        });
    });
    character(tr("Couleur :"), "Color", swatch, {.fields = C::Color}, [=] {
        swatch->setStyleSheet(QStringLiteral("background: %1; border: 1px solid #a0a0a0;").arg(shownColor().name()));
    });

    const std::tuple<QString, const char*, img::CharStyle::Style> toggles[] = {{tr("Faux gras"), "Bold", img::CharStyle::FauxBold},
                                                                             {tr("Faux italique"), "Italic", img::CharStyle::FauxItalic},
                                                                             {tr("Souligné"), "Underline", img::CharStyle::Underline},
                                                                             {tr("Barré"), "Strike", img::CharStyle::Strikethrough}};
    for (const auto& [label, key, bit] : toggles) {
        auto* on = new QCheckBox;
        const img::CharStyle::Style which = bit;
        connect(on, &QCheckBox::clicked, this, [this, which](bool checked) {
            changeOptions([&](img::TextStyle& s) {
                C p;
                p.styles = which;
                p.value.styles = checked ? which : 0;
                s.chars.add(p);
            });
        });
        character(label, key, on, {.styles = which}, [=] { on->setChecked(chars().has(which)); });
    }

    if (!paragraph_) {
        auto* upright = new QCheckBox(tr("Alignement vertical standard des caractères romains"));
        const auto setUpright = [](img::TextStyle& s, bool on) {
            C p;
            p.openType = img::CharStyle::RotateRoman;
            p.value.openType = on ? 0 : img::CharStyle::RotateRoman;
            s.chars.add(p);
        };
        const auto hasUpright = [](const img::TextStyle& s) { return (s.chars.openType & img::CharStyle::RotateRoman) != 0; };
        connect(upright, &QCheckBox::clicked, this, [=, this](bool on) { changeOptions([&](img::TextStyle& s) { setUpright(s, on); }); });
        // Non fixé, l'alignement ne montre pas de coche ; l'inclure redresse donc le texte, quel que soit celui hérité
        line(upright->text(), "Roman", upright, hasUpright, [=](img::TextStyle& s, bool on) {
            if (on) return setUpright(s, true);
            C p;
            p.openType = img::CharStyle::RotateRoman;
            s.chars.remove(p);
        }, [=] { upright->setChecked(hasUpright(style()) && !chars().hasFeature(img::CharStyle::RotateRoman)); });

        grid = pages[2];
        const std::tuple<QString, const char*, img::CharStyle::OpenType> features[] = {
            {tr("Ligatures standard"), "Liga", img::CharStyle::Liga},         {tr("Variantes contextuelles"), "Calt", img::CharStyle::Calt},
            {tr("Ligatures conditionnelles"), "Dlig", img::CharStyle::Dlig},  {tr("Lettres ornées"), "Swsh", img::CharStyle::Swsh},
            {tr("Style ancien"), "Onum", img::CharStyle::Onum},               {tr("Variantes stylistiques"), "Salt", img::CharStyle::Salt},
            {tr("Variantes de titrage"), "Titl", img::CharStyle::Titl},       {tr("Ornements"), "Ornm", img::CharStyle::Ornm},
            {tr("Ordinaux"), "Ordn", img::CharStyle::Ordn},                   {tr("Fractions"), "Frac", img::CharStyle::Frac}};
        for (const auto& [label, key, bit] : features) {
            auto* on = new QCheckBox;
            const img::CharStyle::OpenType which = bit;
            connect(on, &QCheckBox::clicked, this, [this, which](bool checked) {
                changeOptions([&](img::TextStyle& s) {
                    C p;
                    p.openType = which;
                    p.value.openType = checked ? which : 0;
                    s.chars.add(p);
                });
            });
            character(label, key, on, {.openType = which}, [=] { on->setChecked(chars().hasFeature(which)); });
        }
    }

    if (paragraph_) {
        const auto paragraph = [&](const QString& label, const char* key, QWidget* field, P::Field part, std::function<void()> fill) {
            line(label, key, field, [part](const img::TextStyle& s) { return (s.paras.fields & part) != 0; },
                 [part, paras](img::TextStyle& s, bool on) {
                     if (on) s.paras.add({part, paras()});
                     else s.paras.remove(part);
                 }, std::move(fill));
        };
        auto* align = new QComboBox;
        align->addItems({tr("Gauche"), tr("Centre"), tr("Droite"), tr("Justifier, dernière ligne à gauche"), tr("Justifier, dernière ligne centrée"),
                         tr("Justifier, dernière ligne à droite"), tr("Tout justifier")});
        connect(align, &QComboBox::activated, this, [this](int i) {
            changeOptions([&](img::TextStyle& s) {
                img::ParaStyle v;
                if (i < 3) v.align = static_cast<img::ParaStyle::Align>(i);
                else v.justify = static_cast<img::ParaStyle::Justify>(i - 2);
                s.paras.add({P::Alignment, v});
            });
        });
        paragraph(tr("Alignement :"), "Align", align, P::Alignment, [=] {
            const img::ParaStyle p = paras();
            align->setCurrentIndex(p.justify == img::ParaStyle::Justify::None ? static_cast<int>(p.align) : static_cast<int>(p.justify) + 2);
        });
        const std::tuple<QString, const char*, P::Field, float img::ParaStyle::*, double> lengths[] = {
            {tr("Retrait de première ligne :"), "First", P::IndentFirst, &img::ParaStyle::indentFirst, -1296},
            {tr("Retrait de la marge gauche :"), "Left", P::IndentLeft, &img::ParaStyle::indentLeft, -1296},
            {tr("Retrait de la marge droite :"), "Right", P::IndentRight, &img::ParaStyle::indentRight, -1296},
            {tr("Espace avant :"), "Before", P::SpaceBefore, &img::ParaStyle::spaceBefore, 0},
            {tr("Espace après :"), "After", P::SpaceAfter, &img::ParaStyle::spaceAfter, 0}};
        for (const auto& entry : lengths) {
            const P::Field part = std::get<2>(entry);
            float img::ParaStyle::* const member = std::get<3>(entry);
            const double low = std::get<4>(entry);
            auto* b = spin(low, 1296, true);
            connect(b, &QDoubleSpinBox::valueChanged, this, [=, this] {
                changeOptions([&](img::TextStyle& s) {
                    img::ParaStyle v;
                    v.*member = length(b);
                    s.paras.add({part, v});
                });
            });
            paragraph(std::get<0>(entry), std::get<1>(entry), b, part, [=] { showLength(b, low, 1296, paras().*member); });
        }
        auto* automatic = spin(0, img::ParaStyle::kMaxAutoLeading, false);
        automatic->setDecimals(1);
        automatic->setSuffix(tr(" %"));
        connect(automatic, &QDoubleSpinBox::valueChanged, this, [this](double v) {
            changeOptions([&](img::TextStyle& s) {
                img::ParaStyle p;
                p.autoLeading = static_cast<float>(v);
                s.paras.add({P::AutoLeading, p});
            });
        });
        paragraph(tr("Interlignage auto :"), "AutoLeading", automatic, P::AutoLeading, [=] { automatic->setValue(paras().autoLeading); });
    }
    if (paragraph_) {
        grid->setRowStretch(row, 1);
        scroll->setWidget(page);
    }
    options_->hide();
}

void TextStylesPanel::duplicateSelected()
{
    const std::string name = selectedName();
    if (!session_ || (name.empty() && !paragraph_)) return; // « Aucun » ne se duplique pas
    const QString base = name.empty() ? tr("Style de paragraphe de base") : QString::fromStdString(name);
    std::string made;
    const auto duplicate = [&](img::Document& d) {
        made = paragraph_ ? img::duplicateTextStyle(d, true, name, base.toStdString(), tr("  copie ").toStdString())
                          : img::duplicateTextStyle(d, false, name, tr("%1 copie").arg(base).toStdString());
        return !made.empty();
    };
    session_->editTextStyleList(duplicate);
    for (int k = 0; k < list_->count(); ++k)
        if (list_->item(k)->data(kNameRole).toString().toStdString() == made) list_->setCurrentRow(k, QItemSelectionModel::ClearAndSelect);
}

void TextStylesPanel::fillMenu(QMenu& menu)
{
    const bool one = list_->selectedItems().size() <= 1;
    const bool picked = session_ && one && list_->currentItem() && (!selectedName().empty() || paragraph_);
    // L'ordre et les groupes de Photoshop (PhotoCraft #27590, #31500)
    const bool typing = editing_.text && editing_.text();
    menu.addAction(tr("Nouveau style"), this, &TextStylesPanel::createStyle)->setEnabled(new_->isEnabled());
    menu.addAction(tr("Options de style…"), this, [this] { editOptions(selectedName()); })->setEnabled(picked);
    menu.addSeparator();
    menu.addAction(tr("Dupliquer le style"), this, &TextStylesPanel::duplicateSelected)->setEnabled(picked);
    menu.addAction(tr("Supprimer le style"), this, &TextStylesPanel::deleteSelected)->setEnabled(delete_->isEnabled());
    // Grisé quand le texte visé a plusieurs styles (PhotoCraft #27589)
    if (!paragraph_) menu.addAction(tr("Renommer le style"), this, &TextStylesPanel::renameSelected)->setEnabled(picked && (texts().empty() || oneStyle_));
    // Un style de caractère : au menu, même sans remplacement ; jamais pendant une saisie (PhotoCraft #27586)
    menu.addAction(tr("Redéfinir le style"), this, &TextStylesPanel::redefine)->setEnabled(one && redefinable_ && (paragraph_ || !typing));
    menu.addAction(paragraph_ ? tr("Charger les styles de paragraphe…") : tr("Charger les styles de caractères…"), this, &TextStylesPanel::loadStyles)->setEnabled(session_ && one);
    menu.addSeparator();
    menu.addAction(tr("Effacer le remplacement"), this, &TextStylesPanel::clearOverride)->setEnabled(clear_->isEnabled());
    if (menuTail) menuTail(menu);
}
