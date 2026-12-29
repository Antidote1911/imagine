#include "spellingdialog.h"

#include "actionrecorder.h"
#include "canvaswidget.h"
#include "session.h"

#include <QCheckBox>
#include <QDialogButtonBox>
#include <QFormLayout>
#include <QHBoxLayout>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QMessageBox>
#include <QPushButton>
#include <QRegularExpression>
#include <QSettings>
#include <QVBoxLayout>

#include <algorithm>
#include <utility>

namespace {

constexpr int kSuggestions = 8; // comme la boîte de PhotoCraft
bool lastAllLayers = false;     // Vérifier tous les calques, retenu d'une ouverture à l'autre

size_t bytesOf(const QString& s, int at) { return static_cast<size_t>(QStringView(s).left(at).toUtf8().size()); }

} // namespace

QStringList SpellingDialog::userWords() { return QSettings().value(QStringLiteral("prefs/userDictionary")).toStringList(); }

void SpellingDialog::setUserWords(const QStringList& words) { QSettings().setValue(QStringLiteral("prefs/userDictionary"), words); }

SpellingDialog::SpellingDialog(QWidget* parent, Session* session, CanvasWidget* canvas) : QDialog(parent), session_(session), canvas_(canvas)
{
    setObjectName(QStringLiteral("spellingDialog"));
    setWindowTitle(tr("Orthographe"));
    const img::Document& doc = session_->doc();
    openedActive_ = doc.activeOrNone();
    from_ = openedActive_;
    for (int i : doc.selectedLayers()) selected_.append(i);
    if (canvas_ && canvas_->isEditingText() && canvas_->editedContent()) {
        // Pendant la saisie : du point d'insertion à la fin du texte, ou la sélection
        editing_ = true;
        const auto [anchor, caret] = canvas_->textSelection();
        const int len = static_cast<int>(canvas_->editedText().size());
        editStart_ = anchor == caret ? caret : std::min(anchor, caret);
        editAfter_ = anchor == caret ? 0 : len - std::max(anchor, caret);
    }

    auto* root = new QHBoxLayout(this);
    auto* left = new QVBoxLayout;
    auto* form = new QFormLayout;
    wordLabel_ = new QLabel(tr("Absent du dictionnaire :"));
    word_ = new QLineEdit;
    word_->setObjectName(QStringLiteral("spellingWord"));
    word_->setReadOnly(true);
    word_->setEnabled(false);
    form->addRow(wordLabel_, word_);
    changeTo_ = new QLineEdit;
    changeTo_->setObjectName(QStringLiteral("spellingChangeTo"));
    form->addRow(tr("Remplacer par :"), changeTo_);
    left->addLayout(form);
    left->addWidget(new QLabel(tr("Suggestions :")));
    suggestions_ = new QListWidget;
    suggestions_->setObjectName(QStringLiteral("spellingSuggestions"));
    suggestions_->setMinimumHeight(6 * suggestions_->fontMetrics().height());
    left->addWidget(suggestions_, 1);
    language_ = new QLabel;
    left->addWidget(language_);
    allLayers_ = new QCheckBox(tr("Vérifier tous les calques"));
    allLayers_->setObjectName(QStringLiteral("spellingAllLayers"));
    // Pendant la saisie : grisée et décochée, le choix retenu reste (PhotoCraft #14186)
    allLayers_->setChecked(!editing_ && lastAllLayers);
    allLayers_->setEnabled(!editing_);
    left->addWidget(allLayers_);
    complete_ = new QLabel(tr("Vérification de l'orthographe terminée."));
    complete_->setAlignment(Qt::AlignCenter);
    left->addWidget(complete_);
    root->addLayout(left, 1);

    auto* right = new QVBoxLayout;
    const auto button = [&](const char* name, const QString& text) {
        auto* b = new QPushButton(text);
        b->setObjectName(QLatin1String(name));
        b->setAutoDefault(false);
        right->addWidget(b);
        return b;
    };
    QPushButton* done = button("spellingDone", tr("Terminer"));
    done->setDefault(true);
    right->addSpacing(8);
    connect(button("spellingIgnore", tr("Ignorer")), &QPushButton::clicked, this, &SpellingDialog::ignore);
    connect(button("spellingIgnoreAll", tr("Tout ignorer")), &QPushButton::clicked, this, &SpellingDialog::ignoreAll);
    connect(button("spellingChange", tr("Remplacer")), &QPushButton::clicked, this, &SpellingDialog::change);
    connect(button("spellingChangeAll", tr("Tout remplacer")), &QPushButton::clicked, this, &SpellingDialog::changeAll);
    connect(button("spellingAdd", tr("Ajouter")), &QPushButton::clicked, this, &SpellingDialog::addWord);
    right->addStretch();
    root->addLayout(right);
    connect(done, &QPushButton::clicked, this, &SpellingDialog::finish);
    connect(allLayers_, &QCheckBox::toggled, this, &SpellingDialog::setAllLayers);
    // Un clic sur une suggestion la met dans Remplacer par ; un double clic remplace
    connect(suggestions_, &QListWidget::currentTextChanged, this, [this](const QString& s) {
        if (!s.isEmpty()) changeTo_->setText(s);
    });
    connect(suggestions_, &QListWidget::itemActivated, this, [this](QListWidgetItem* it) {
        changeTo_->setText(it->text());
        change();
    });
}

QPushButton* SpellingDialog::button(const char* name) const { return findChild<QPushButton*>(QLatin1String(name)); }

QString SpellingDialog::textOf(int layer) const
{
    if (editing_) return canvas_->editedText();
    const img::Layer& l = session_->doc().layer(layer);
    return l.text ? QString::fromStdString(l.text->text) : QString();
}

void SpellingDialog::relist()
{
    items_.clear();
    passed_.clear();
    const auto user = acceptedWords();
    const auto check = [&](int layer, const img::TextContent& t, int from, int to) {
        QSet<QString> ok = user;
        for (const auto& [l, w] : ignored_)
            if (l == layer) ok.insert(w);
        for (const spell::Misspelling& m : spell::misspellings(t, ok, kSuggestions)) {
            // Un mot qui n'est qu'en partie dans la plage reste relevé (PhotoCraft #14186)
            if (m.end <= from || m.start >= to) continue;
            items_.append({layer, m.start, m.end, m.word, m.suggestions, m.language});
        }
    };
    if (editing_) {
        const img::TextContent* t = canvas_->editedContent();
        const int len = static_cast<int>(canvas_->editedText().size());
        const int end = std::max(0, len - editAfter_);
        check(-1, *t, std::min(editStart_, end), end);
        return;
    }
    // Calques dans l'ordre de la pile, du bas vers le haut ; départ au calque actif, puis on repart du bas
    const img::Document& doc = session_->doc();
    const bool all = allLayers_->isChecked();
    std::vector<int> order;
    for (int i = 0; i < doc.layerCount(); ++i)
        if (!all || doc.layer(i).text) order.push_back(i); // décochée : le départ peut être un calque d'une autre sorte
    const auto at = std::find(order.begin(), order.end(), from_);
    if (at != order.end()) std::rotate(order.begin(), at, order.end());
    else std::reverse(order.begin(), order.end()); // sans départ : de haut en bas
    for (int i : order) {
        const img::Layer& l = doc.layer(i);
        if (!l.text || (!all && !selected_.contains(i) && i != from_)) continue;
        if (!l.visible || (l.allLocks() & img::LockAll)) {
            passed_.append({i, !l.visible ? Pass::Hidden : Pass::Locked, static_cast<int>(items_.size())});
            continue;
        }
        check(i, *l.text, 0, static_cast<int>(QString::fromStdString(l.text->text).size()));
    }
}

bool SpellingDialog::start()
{
    relist();
    advance();
    return !done_;
}

void SpellingDialog::advance()
{
    while (!done_) {
        const int at = index_;
        const Passed* reached = nullptr;
        for (const Passed& p : passed_)
            if (p.at <= at && !answered_.contains(p.layer)) {
                reached = &p;
                break;
            }
        if (reached) {
            const Passed p = *reached;
            answered_.insert(p.layer);
            if (skipAll_.contains(int(p.why))) continue;
            const QString name = QString::fromStdString(session_->doc().layer(p.layer).name);
            QMessageBox box(QMessageBox::Warning, tr("Imagine"),
                            p.why == Pass::Hidden
                                ? tr("Le calque de texte « %1 » est masqué : son orthographe ne peut pas être vérifiée. Passer ce calque masqué et poursuivre la vérification ?").arg(name)
                                : tr("Le calque de texte « %1 » est verrouillé : son orthographe ne peut pas être vérifiée. Passer ce calque verrouillé et poursuivre la vérification ?").arg(name),
                            QMessageBox::NoButton, isVisible() ? this : parentWidget());
            box.setObjectName(QStringLiteral("spellingSkip"));
            QPushButton* skip = box.addButton(tr("Passer"), QMessageBox::AcceptRole);
            QPushButton* cancel = box.addButton(tr("Annuler"), QMessageBox::RejectRole);
            QPushButton* skipAll = box.addButton(tr("Tout passer"), QMessageBox::ActionRole);
            box.setDefaultButton(skip);
            box.exec();
            if (box.clickedButton() == cancel || !box.clickedButton()) {
                finish();
                return;
            }
            if (box.clickedButton() == skipAll) skipAll_.insert(int(p.why));
            continue;
        }
        if (index_ >= items_.size()) {
            refresh();
            leaveEdit();
            QMessageBox box(QMessageBox::Information, tr("Imagine"), tr("Vérification de l'orthographe terminée."), QMessageBox::Ok, isVisible() ? this : parentWidget());
            box.setObjectName(QStringLiteral("spellingComplete"));
            box.exec();
            finish();
            return;
        }
        refresh();
        follow();
        return;
    }
}

void SpellingDialog::follow()
{
    const Item* it = current();
    if (!it) return;
    if (editing_) return canvas_->setTextSelection(it->start, it->end);
    const int start = it->start, end = it->end, layer = it->layer;
    leaveEdit();
    if (session_->doc().activeOrNone() != layer) session_->setActiveLayer(layer);
    if (!canvas_) return;
    // Amené dans la vue et choisi dans la saisie de son calque, comme Photoshop (PhotoCraft #14188). Un masque de texte ferait
    // de cette saisie une sélection : le mot y est surligné
    canvas_->showTextMatch(CanvasWidget::TextMatch{session_->doc().layer(layer).uid, start, end});
    if (!canvas_->typeMaskTool() && canvas_->editTextLayer(layer)) {
        shownInEdit_ = true;
        canvas_->setTextSelection(start, end);
    }
}

void SpellingDialog::leaveEdit()
{
    if (!std::exchange(shownInEdit_, false) || !canvas_->isEditingText()) return;
    canvas_->commitText(false); // rien n'y a été tapé : aucune étape
}

void SpellingDialog::refresh()
{
    const Item* it = current();
    word_->setText(it ? it->word : QString());
    // Sans suggestion, le mot lui-même ; taper le remplace aussitôt, à chaque mot (PhotoCraft #14181)
    changeTo_->setText(!it ? QString() : it->suggestions.isEmpty() ? it->word : it->suggestions.first());
    changeTo_->setEnabled(it);
    if (it) {
        changeTo_->setFocus();
        changeTo_->selectAll();
    }
    suggestions_->blockSignals(true);
    suggestions_->clear();
    if (it) suggestions_->addItems(it->suggestions);
    if (suggestions_->count()) suggestions_->setCurrentRow(0);
    suggestions_->blockSignals(false);
    language_->setText(it ? tr("Langue : %1").arg(spell::languageName(it->language)) : QString());
    complete_->setVisible(!it);
    for (const char* name : {"spellingIgnore", "spellingIgnoreAll", "spellingChange", "spellingChangeAll", "spellingAdd"}) button(name)->setEnabled(it);
}

bool SpellingDialog::replaceIn(int layer, const QList<QPair<int, int>>& ranges, const QString& with)
{
    if (ranges.isEmpty()) return false;
    if (editing_) {
        // Dans le texte en cours : chaque remplacement est un pas de la saisie, depuis la fin
        for (auto r = ranges.rbegin(); r != ranges.rend(); ++r) {
            canvas_->setTextSelection(r->first, r->second);
            canvas_->pasteText(with);
        }
        return true;
    }
    leaveEdit();
    img::TextContent t = *session_->doc().layer(layer).text;
    const QString text = QString::fromStdString(t.text);
    for (auto r = ranges.rbegin(); r != ranges.rend(); ++r) t.replaceText(bytesOf(text, r->first), bytesOf(text, r->second), with.toStdString());
    session_->setLayerText(layer, t);
    // Toutes les corrections d'une ouverture : un seul état d'historique (PhotoCraft #14177)
    if (committed_) session_->amendLast();
    else session_->commit(tr("Orthographe"));
    committed_ = true;
    return true;
}

void SpellingDialog::ignore()
{
    if (!current()) return;
    ++index_;
    advance();
}

void SpellingDialog::ignoreAll()
{
    const Item* it = current();
    if (!it) return;
    ignored_.append({it->layer, spell::dictionaryKey(it->word)});
    relist();
    advance();
}

void SpellingDialog::change()
{
    const Item* it = current();
    if (!it) return;
    const Item item = *it;
    // Le mot doit être toujours là
    if (textOf(item.layer).mid(item.start, item.end - item.start) == item.word) replaceIn(item.layer, {{item.start, item.end}}, changeTo_->text());
    relist();
    advance();
}

void SpellingDialog::changeAll()
{
    const Item* it = current();
    if (!it) return;
    const Item item = *it;
    // Chaque occurrence du mot entier, casse respectée, dans le calque du mot seulement (PhotoCraft #14176)
    const QString text = textOf(item.layer);
    QList<QPair<int, int>> hits;
    for (const auto& r : spell::words(text))
        if (text.mid(r.first, r.second - r.first) == item.word) hits.append(r);
    replaceIn(item.layer, hits, changeTo_->text());
    relist();
    index_ = std::min(index_, static_cast<int>(items_.size()));
    advance();
}

void SpellingDialog::addWord()
{
    const Item* it = current();
    if (!it) return;
    addUserWord(it->word.trimmed());
    if (canvas_) canvas_->refreshSpelling();
    relist();
    advance();
}

QSet<QString> SpellingDialog::acceptedWords()
{
    QSet<QString> user;
    for (const auto& w : userWords()) user.insert(spell::dictionaryKey(w));
    return user;
}

void SpellingDialog::addUserWord(const QString& word)
{
    if (word.isEmpty() || word.contains(QRegularExpression(QStringLiteral("\\s")))) return;
    QStringList words = userWords();
    if (!std::any_of(words.begin(), words.end(), [&](const QString& w) { return w.compare(word, Qt::CaseInsensitive) == 0; })) {
        words.append(word);
        std::stable_sort(words.begin(), words.end(), [](const QString& a, const QString& b) { return a.toLower() < b.toLower(); });
        setUserWords(words);
    }
}

void SpellingDialog::setAllLayers(bool on)
{
    if (editing_) return;
    lastAllLayers = on;
    index_ = 0;
    answered_.clear();
    relist();
    advance();
}

void SpellingDialog::finish()
{
    if (done_) return;
    done_ = true;
    leaveEdit();
    if (canvas_ && !editing_) canvas_->showTextMatch({});
    // Le calque actif d'avant la vérification (PhotoCraft #14188)
    if (!editing_ && openedActive_ >= 0 && openedActive_ < session_->doc().layerCount() && session_->doc().activeOrNone() != openedActive_)
        session_->setActiveLayer(openedActive_);
    if (isVisible()) accept();
}

void runSpelling(QWidget* parent, Session* session, CanvasWidget* canvas, std::optional<bool> allLayers)
{
    if (allLayers) lastAllLayers = *allLayers;
    SpellingDialog dlg(parent, session, canvas);
    if (!dlg.start()) return;
    dlg.exec();
    dlg.finish(); // Échap, fermeture
    // L'étape rouvre sa boîte, avec ce seul choix (PhotoCraft recorded_step)
    recorder::insteadCommand("edit.checkSpelling", {lastAllLayers ? "x:allLayers=1" : "x:allLayers=0"}, true);
}
