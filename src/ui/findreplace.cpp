#include "findreplace.h"

#include "canvaswidget.h"
#include "core/document.h"
#include "core/textlayer.h"
#include "session.h"

#include <QCheckBox>
#include <QFormLayout>
#include <QGridLayout>
#include <QHBoxLayout>
#include <QKeyEvent>
#include <QLabel>
#include <QLineEdit>
#include <QMessageBox>
#include <QPushButton>
#include <QScopedValueRollback>
#include <QSettings>
#include <QVBoxLayout>

#include <algorithm>

namespace {

// Un caractère comparé : en minuscule sans casse respectée, sans ses accents quand on les ignore
QString normalized(QChar c, bool caseSensitive, bool ignoreAccents)
{
    QString s(c);
    if (ignoreAccents) {
        QString base;
        for (QChar d : s.normalized(QString::NormalizationForm_D))
            if (!d.isMark()) base += d;
        s = base;
    }
    return caseSensitive ? s : s.toLower();
}

bool wordChar(QChar c) { return c.isLetterOrNumber() || c == QLatin1Char('_'); }

} // namespace

QList<QPair<int, int>> findTextMatches(const QString& text, const QString& find, bool caseSensitive, bool wholeWord, bool ignoreAccents)
{
    QList<QPair<int, int>> out;
    QString needle;
    for (QChar c : find) needle += normalized(c, caseSensitive, ignoreAccents);
    if (needle.isEmpty()) return out;
    int at = 0;
    while (at < text.size()) {
        // Sans accents, une occurrence ne commence pas sur une marque
        if (ignoreAccents && normalized(text[at], caseSensitive, true).isEmpty()) {
            ++at;
            continue;
        }
        QString hay;
        int end = at;
        while (end < text.size() && hay.size() < needle.size()) hay += normalized(text[end++], caseSensitive, ignoreAccents);
        if (hay == needle) {
            if (ignoreAccents)
                while (end < text.size() && normalized(text[end], caseSensitive, true).isEmpty()) ++end; // marques qui suivent
            int b = at - 1;
            while (ignoreAccents && b >= 0 && normalized(text[b], caseSensitive, true).isEmpty()) --b;
            const bool before = b >= 0 && wordChar(text[b]);
            const bool after = end < text.size() && wordChar(text[end]);
            if (!wholeWord || (!before && !after)) {
                out.append({at, end});
                at = end;
                continue;
            }
        }
        ++at;
    }
    return out;
}

FindReplaceDialog::FindReplaceDialog(QWidget* parent, Session* session, CanvasWidget* canvas)
    : QDialog(parent), session_(session), canvas_(canvas)
{
    setWindowTitle(tr("Rechercher et remplacer du texte"));
    const img::Document& doc = session->doc();
    for (int i = 0; i < doc.layerCount(); ++i)
        if (doc.isSelected(i)) scope_.append(doc.layer(i).uid);
    if (doc.hasActive()) active_ = doc.activeLayer()->uid;
    const QSettings settings; // champs et cases de la dernière fois, même avant un redémarrage
    allLayers_ = settings.value(QStringLiteral("findReplace/allLayers"), true).toBool();
    auto* main = new QHBoxLayout(this);
    auto* left = new QVBoxLayout;
    auto* form = new QFormLayout;
    find_ = new QLineEdit;
    find_->setObjectName(QStringLiteral("findWhat"));
    find_->setMaxLength(255);
    find_->setText(settings.value(QStringLiteral("findReplace/find")).toString().left(255));
    change_ = new QLineEdit;
    change_->setObjectName(QStringLiteral("changeTo"));
    change_->setMaxLength(255);
    change_->setText(settings.value(QStringLiteral("findReplace/replace")).toString().left(255));
    form->addRow(tr("Rechercher :"), find_);
    form->addRow(tr("Remplacer par :"), change_);
    left->addLayout(form);
    const auto check = [this](const QString& text, const QString& name, bool on) {
        auto* c = new QCheckBox(text);
        c->setObjectName(name);
        c->installEventFilter(this);
        c->setChecked(on);
        return c;
    };
    const auto kept = [&settings](const char* key, bool on) { return settings.value(QStringLiteral("findReplace/") + QLatin1String(key), on).toBool(); };
    all_ = check(tr("Rechercher dans tous les calques"), QStringLiteral("findAllLayers"), allLayers());
    all_->setEnabled(!editing());
    forward_ = check(tr("Vers l'avant"), QStringLiteral("findForward"), kept("forward", true));
    case_ = check(tr("Respecter la casse"), QStringLiteral("findCase"), kept("caseSensitive", false));
    whole_ = check(tr("Mot entier"), QStringLiteral("findWhole"), kept("wholeWord", false));
    accents_ = check(tr("Ignorer les accents"), QStringLiteral("findAccents"), kept("ignoreAccents", false));
    auto* grid = new QGridLayout;
    grid->addWidget(all_, 0, 0);
    grid->addWidget(forward_, 0, 1);
    grid->addWidget(case_, 1, 0);
    grid->addWidget(whole_, 1, 1);
    grid->addWidget(accents_, 2, 0);
    left->addLayout(grid);
    status_ = new QLabel;
    status_->setObjectName(QStringLiteral("findStatus"));
    left->addWidget(status_);
    left->addStretch();
    main->addLayout(left, 1);

    auto* buttons = new QVBoxLayout;
    const auto button = [&](const QString& text, const QString& name) {
        auto* b = new QPushButton(text);
        b->setObjectName(name);
        b->setAutoDefault(false); // Entrée est aux champs ; sur un bouton choisi, keyPressEvent le presse
        buttons->addWidget(b);
        return b;
    };
    QPushButton* done = button(tr("Terminé"), QStringLiteral("findDone"));
    next_ = button(tr("Rechercher le suivant"), QStringLiteral("findNext"));
    one_ = button(tr("Remplacer"), QStringLiteral("findReplace"));
    everything_ = button(tr("Tout remplacer"), QStringLiteral("findReplaceAll"));
    both_ = button(tr("Rechercher/Remplacer"), QStringLiteral("findReplaceFind"));
    buttons->addStretch();
    main->addLayout(buttons);
    const auto otherSearch = [this] {
        endRound();
        remember();
        syncButtons();
    };
    connect(find_, &QLineEdit::textChanged, this, otherSearch);
    connect(change_, &QLineEdit::textChanged, this, &FindReplaceDialog::remember);
    connect(all_, &QCheckBox::toggled, this, [this](bool on) {
        if (!editing()) allLayers_ = on;
    });
    for (QCheckBox* c : {all_, forward_, case_, whole_, accents_}) connect(c, &QCheckBox::toggled, this, otherSearch);
    connect(done, &QPushButton::clicked, this, &QDialog::accept);
    connect(next_, &QPushButton::clicked, this, [this] { run(Action::Find); });
    connect(one_, &QPushButton::clicked, this, [this] { run(Action::Change); });
    connect(both_, &QPushButton::clicked, this, [this] { run(Action::ChangeFind); });
    connect(everything_, &QPushButton::clicked, this, [this] { run(Action::ChangeAll); });
    connect(session, &Session::historyChanged, this, &FindReplaceDialog::checkMatch);
    connect(session, &Session::layersChanged, this, &FindReplaceDialog::checkMatch);
    if (canvas) {
        connect(canvas, &CanvasWidget::textCaretMoved, this, &FindReplaceDialog::checkMatch);
        connect(canvas, &CanvasWidget::textEditChanged, this, &FindReplaceDialog::checkMatch);
    }
    connect(session, &QObject::destroyed, this, &QDialog::reject);
    syncButtons();
    focusFind();
}

void FindReplaceDialog::remember() const
{
    QSettings settings;
    settings.setValue(QStringLiteral("findReplace/find"), find_->text());
    settings.setValue(QStringLiteral("findReplace/replace"), change_->text());
    settings.setValue(QStringLiteral("findReplace/allLayers"), allLayers_);
    settings.setValue(QStringLiteral("findReplace/forward"), forward_->isChecked());
    settings.setValue(QStringLiteral("findReplace/caseSensitive"), case_->isChecked());
    settings.setValue(QStringLiteral("findReplace/wholeWord"), whole_->isChecked());
    settings.setValue(QStringLiteral("findReplace/ignoreAccents"), accents_->isChecked());
}

void FindReplaceDialog::focusFind()
{
    find_->setFocus();
    find_->selectAll();
}

bool FindReplaceDialog::editing() const { return canvas_ && canvas_->isEditingText() && !canvas_->showsMatchInEdit(); }

int FindReplaceDialog::indexOf(uint64_t uid) const
{
    if (!session_ || !uid) return -1;
    const img::Document& doc = session_->doc();
    for (int i = 0; i < doc.layerCount(); ++i)
        if (doc.layer(i).uid == uid) return i;
    return -1;
}

bool FindReplaceDialog::matchStands() const
{
    if (!found_ || !session_) return false;
    const QPair<int, int> here{start_, end_};
    if (editing()) return layer_ == 0 && matches(canvas_->editedText()).contains(here);
    // Montrée dans une saisie, elle en est toujours la sélection (PhotoCraft has_match)
    if (inEdit_ && (!canvas_ || !canvas_->showsMatchInEdit() || canvas_->textSelection() != std::pair{start_, end_})) return false;
    const int i = indexOf(layer_);
    return i >= 0 && session_->doc().layer(i).text && matches(i).contains(here);
}

bool FindReplaceDialog::joinsHistory() const
{
    if (!states_) return false;
    const auto& history = session_->history();
    return !history.canRedo() && history.stateId(history.index()) == state_;
}

void FindReplaceDialog::syncButtons()
{
    const bool text = !find_->text().isEmpty(), match = text && matchStands();
    next_->setEnabled(text);
    everything_->setEnabled(text);
    one_->setEnabled(match);
    both_->setEnabled(match);
}

void FindReplaceDialog::checkMatch()
{
    if (working_ || closed_ || !session_) return;
    if (found_ && !matchStands()) {
        found_ = false;
        if (canvas_) canvas_->showTextMatch({}); // la saisie reste ouverte : on y travaille peut-être
    }
    syncButtons();
}

// Entrée : dans un champ, le calque suivant (la recherche pendant la saisie ; Terminé si un seul calque est cherché) ; sur un
// bouton, le bouton
void FindReplaceDialog::keyPressEvent(QKeyEvent* e)
{
    if ((e->key() != Qt::Key_Return && e->key() != Qt::Key_Enter) || (e->modifiers() & ~Qt::KeypadModifier)) return QDialog::keyPressEvent(e);
    QWidget* at = focusWidget();
    if (auto* b = qobject_cast<QPushButton*>(at)) return b->click();
    const bool find = at == find_;
    if (!find && at != change_) return;
    if (find && editing() && !find_->text().isEmpty()) return run(Action::Find);
    if (editing() || !allLayers()) return accept();
    if (find_->text().isEmpty()) return;
    run(Action::NextLayer);
    if (!closed_) at->setFocus(); // Entrée garde son champ
}

// Espace laisse les cases comme elles sont, comme dans Photoshop (PhotoCraft #18267)
bool FindReplaceDialog::eventFilter(QObject* o, QEvent* e)
{
    if ((e->type() == QEvent::KeyPress || e->type() == QEvent::KeyRelease) && static_cast<QKeyEvent*>(e)->key() == Qt::Key_Space) return true;
    return QDialog::eventFilter(o, e);
}

// La saisie d'un texte a pu commencer ou finir pendant que la fenêtre était derrière
bool FindReplaceDialog::event(QEvent* e)
{
    if (e->type() == QEvent::WindowActivate && all_ && all_->isEnabled() == editing()) {
        all_->setEnabled(!editing());
        all_->setChecked(allLayers());
        endRound();
        syncButtons();
    }
    return QDialog::event(e);
}

void FindReplaceDialog::run(Action action)
{
    if (closed_ || !session_ || find_->text().isEmpty()) return;
    if (canvas_ && (canvas_->isStroking() || canvas_->isTransforming())) return; // le geste en cours dans l'image d'abord
    bool found = false;
    const bool changes = action == Action::Change || action == Action::ChangeFind;
    if (changes && !matchStands()) return syncButtons();
    switch (action) {
    case Action::Find: found = findNext(); break;
    case Action::NextLayer: found = nextLayer(); break;
    case Action::Change: replace(); break;
    case Action::ChangeFind: found = replaceFind(); break;
    case Action::ChangeAll: replaceAll(); break;
    }
    if (closed_) return;
    syncButtons();
    if (found && action != Action::NextLayer) {
        change_->setFocus();
        change_->selectAll();
    }
    if (!found && (action == Action::Find || action == Action::ChangeFind || action == Action::ChangeAll)) endMessage();
}

// Au bout de la recherche : les remplacements depuis l'ouverture ; OK ferme la fenêtre
void FindReplaceDialog::endMessage()
{
    const QString key = QStringLiteral("findReplace/skipEnd");
    if (!QSettings().value(key).toBool()) {
        QMessageBox box(QMessageBox::Information, windowTitle(),
                        replacements_ == 0   ? tr("Aucune occurrence trouvée, aucun remplacement effectué.")
                        : replacements_ == 1 ? tr("Plus aucune occurrence, un remplacement effectué.")
                                             : tr("Plus aucune occurrence, %1 remplacements effectués.").arg(replacements_),
                        QMessageBox::Ok, isVisible() ? this : parentWidget());
        box.setObjectName(QStringLiteral("findReplaceEnd"));
        auto* never = new QCheckBox(tr("Ne plus afficher"));
        box.setCheckBox(never);
        const QPointer<FindReplaceDialog> alive(this);
        box.exec();
        if (never->isChecked()) QSettings().setValue(key, true);
        if (!alive) return;
    }
    accept();
}

QList<FindReplaceDialog::Candidate> FindReplaceDialog::layers() const
{
    const img::Document& doc = session_->doc();
    QList<Candidate> out;
    for (int i = 0; i < doc.layerCount(); ++i) {
        const img::Layer& l = doc.layer(i);
        if (!l.text || (!allLayers() && !scope_.contains(l.uid))) continue;
        out.append({i, !doc.shown(i) ? Pass::Hidden : l.allLocks() & img::LockAll ? Pass::Locked : Pass::None});
    }
    if (!forward_->isChecked()) std::reverse(out.begin(), out.end());
    return out;
}

QList<QPair<int, int>> FindReplaceDialog::matches(const QString& text) const
{
    return findTextMatches(text, find_->text(), case_->isChecked(), whole_->isChecked(), accents_->isChecked());
}

QList<QPair<int, int>> FindReplaceDialog::matches(int layer) const
{
    return matches(QString::fromStdString(session_->doc().layer(layer).text->text));
}

bool FindReplaceDialog::passes(const Candidate& c)
{
    const bool hidden = c.blocked == Pass::Hidden;
    const QString key = hidden ? QStringLiteral("findReplace/skipHidden") : QStringLiteral("findReplace/skipLocked");
    if (skipAll_.contains(int(c.blocked)) || QSettings().value(key).toBool()) return true;
    const QString name = QString::fromStdString(session_->doc().layer(c.layer).name);
    QMessageBox box(QMessageBox::Warning, tr("Imagine"),
                    hidden ? tr("Le calque de texte « %1 » est masqué : la recherche ne peut pas s'y faire. Passer ce calque masqué et poursuivre la recherche ?").arg(name)
                           : tr("Le calque de texte « %1 » est verrouillé : la recherche ne peut pas s'y faire. Passer ce calque verrouillé et poursuivre la recherche ?").arg(name),
                    QMessageBox::NoButton, isVisible() ? this : parentWidget());
    box.setObjectName(QStringLiteral("findReplaceSkip"));
    QPushButton* skip = box.addButton(tr("Passer"), QMessageBox::AcceptRole);
    QPushButton* cancel = box.addButton(tr("Annuler"), QMessageBox::RejectRole);
    QPushButton* skipAll = box.addButton(tr("Tout passer"), QMessageBox::ActionRole);
    box.setDefaultButton(skip);
    auto* never = new QCheckBox(tr("Ne plus afficher"));
    box.setCheckBox(never);
    box.exec();
    if (!box.clickedButton() || box.clickedButton() == cancel) {
        // Annuler reprend les remplacements de la fenêtre, s'ils forment un seul état que rien n'a suivi
        show(-1);
        if (states_ == 1 && joinsHistory()) session_->deleteHistoryFrom(session_->history().index());
        else if (replacements_) emit session_->refused(tr("Annuler n'a pas pu reprendre les remplacements : d'autres changements les ont suivis."));
        states_ = 0;
        done(QDialog::Rejected);
        return false;
    }
    if (never->isChecked()) QSettings().setValue(key, true);
    if (box.clickedButton() == skipAll || never->isChecked()) skipAll_.append(int(c.blocked));
    return true;
}

void FindReplaceDialog::show(int layer)
{
    if (!canvas_ || editing()) return;
    leaveEdit();
    if (layer < 0) return canvas_->showTextMatch({});
    const QScopedValueRollback working(working_, true);
    canvas_->showTextMatch(CanvasWidget::TextMatch{session_->doc().layer(layer).uid, start_, end_});
    // Un masque de texte ferait de cette saisie une sélection : l'occurrence y reste seulement surlignée
    inEdit_ = openEdit ? openEdit(layer) : !canvas_->typeMaskTool() && canvas_->editTextLayer(layer);
    if (inEdit_) canvas_->showMatchInEdit(start_, end_);
}

void FindReplaceDialog::leaveEdit()
{
    inEdit_ = false;
    CanvasWidget* view = canvas_ && session_ ? canvas_->textView() : nullptr; // la saisie a pu passer dans une autre vue
    if (!view || !view->showsMatchInEdit()) return;
    const QScopedValueRollback working(working_, true);
    view->commitText(false);
}

void FindReplaceDialog::endRound()
{
    layer_ = origin_ = 0;
    found_ = false;
    skipAll_.clear();
    show(-1);
}

// Pendant la saisie : depuis le point d'insertion ou la sélection, jusqu'au bout du texte
bool FindReplaceDialog::findInEdit(int from, int to)
{
    const auto m = matches(canvas_->editedText());
    const QPair<int, int>* hit = nullptr;
    if (forward_->isChecked()) {
        for (auto it = m.begin(); it != m.end() && !hit; ++it)
            if (it->first >= to) hit = &*it;
    } else {
        for (auto it = m.rbegin(); it != m.rend() && !hit; ++it)
            if (it->second <= from) hit = &*it;
    }
    found_ = hit;
    if (hit) {
        layer_ = 0;
        start_ = hit->first, end_ = hit->second;
        canvas_->setTextSelection(start_, end_);
        canvas_->revealTextSelection();
    }
    status_->setText(hit ? QString() : tr("Recherche terminée."));
    return found_;
}

bool FindReplaceDialog::findNext()
{
    if (find_->text().isEmpty() || closed_ || !session_) return false;
    if (editing()) {
        const auto [anchor, caret] = canvas_->textSelection();
        return findInEdit(std::min(anchor, caret), std::max(anchor, caret));
    }
    leaveEdit();
    // Le texte du calque de l'occurrence a changé d'ailleurs, ou ce calque n'est plus là : le parcours recommence
    if (const int i = indexOf(layer_); layer_ && (i < 0 || !session_->doc().layer(i).text || QString::fromStdString(session_->doc().layer(i).text->text) != searched_)) endRound();
    const QList<Candidate> list = layers();
    const bool forward = forward_->isChecked();
    // Départ : le calque de l'occurrence trouvée, sinon le calque actif (ou le premier calque de texte après lui) ; avec
    // plusieurs calques choisis, le premier d'entre eux
    int start = 0;
    const int found = indexOf(layer_), from = found >= 0 ? found : !allLayers() && scope_.size() > 1 ? -1 : session_->doc().activeOrNone();
    if (from >= 0)
        for (int k = 0; k < list.size(); ++k)
            if (forward ? list[k].layer >= from : list[k].layer <= from) {
                start = k;
                break;
            }
    bool searched = false;
    for (int step = 0; step < list.size(); ++step) {
        const Candidate c = list[(start + step) % list.size()];
        if (c.blocked != Pass::None) {
            if (!passes(c)) return false;
            continue;
        }
        const int layer = c.layer;
        const uint64_t uid = session_->doc().layer(layer).uid;
        if (!origin_) origin_ = uid;
        else if (searched && uid == origin_) break; // le parcours a fait le tour
        searched = true;
        const QList<QPair<int, int>> m = matches(layer);
        const bool same = step == 0 && layer == found;
        const QPair<int, int>* hit = nullptr;
        if (forward) {
            for (const auto& r : m)
                if (!same || r.first >= end_) {
                    hit = &r;
                    break;
                }
        } else {
            for (auto it = m.rbegin(); it != m.rend(); ++it)
                if (!same || it->second <= start_) {
                    hit = &*it;
                    break;
                }
        }
        if (hit) {
            layer_ = uid, searched_ = QString::fromStdString(session_->doc().layer(layer).text->text), start_ = hit->first, end_ = hit->second;
            found_ = true;
            if (session_->doc().activeOrNone() != layer) session_->setActiveLayer(layer);
            show(layer);
            status_->setText(tr("Trouvé dans « %1 ».").arg(QString::fromStdString(session_->doc().layer(layer).name)));
            return true;
        }
    }
    endRound();
    status_->setText(tr("Recherche terminée."));
    return false;
}

// Le calque où l'on est compte comme fait : la recherche part de son bout, et un nouveau tour commence là
bool FindReplaceDialog::nextLayer()
{
    if (closed_ || !session_ || editing()) return false;
    const uint64_t from = indexOf(layer_) >= 0 ? layer_ : session_->doc().hasActive() ? session_->doc().activeLayer()->uid : 0;
    endRound();
    const int i = indexOf(from);
    for (const Candidate& c : layers())
        if (c.layer == i && c.blocked == Pass::None) {
            layer_ = from;
            searched_ = QString::fromStdString(session_->doc().layer(i).text->text);
            start_ = end_ = forward_->isChecked() ? int(searched_.size()) : 0;
        }
    return findNext();
}

bool FindReplaceDialog::replaceIn(int layer, const QList<QPair<int, int>>& ranges)
{
    replacements_ += int(ranges.size());
    if (editing()) {
        // Chaque remplacement est un pas de la saisie, depuis la fin
        for (auto it = ranges.rbegin(); it != ranges.rend(); ++it) {
            canvas_->setTextSelection(it->first, it->second);
            canvas_->pasteText(change_->text());
        }
        return true;
    }
    // Chaque remplacement prend le style du premier caractère remplacé ; depuis la fin, les places restent justes
    img::TextContent t = *session_->doc().layer(layer).text;
    const QString text = QString::fromStdString(t.text);
    const auto at = [&text](int i) { return static_cast<size_t>(QStringView(text).left(i).toUtf8().size()); };
    for (auto it = ranges.rbegin(); it != ranges.rend(); ++it) t.replaceText(at(it->first), at(it->second), change_->text().toStdString());
    working_ = true;
    session_->setLayerText(layer, t);
    // Un seul état d'historique pour toute la fenêtre, tant que rien d'autre ne s'y glisse
    if (joinsHistory()) session_->amendLast();
    else {
        session_->commit(tr("Rechercher et remplacer"));
        ++states_;
    }
    state_ = session_->history().stateId(session_->history().index());
    working_ = false;
    if (session_->doc().layer(layer).uid == layer_) searched_ = QString::fromStdString(session_->doc().layer(layer).text->text);
    return true;
}

bool FindReplaceDialog::replace()
{
    if (!matchStands()) return false; // l'occurrence doit être toujours là
    const QPair<int, int> replaced{start_, end_};
    end_ = start_ + int(change_->text().size());
    if (!forward_->isChecked()) end_ = start_; // vers l'arrière : on repart du début du remplacement
    found_ = false;
    show(-1);
    return replaceIn(indexOf(layer_), {replaced});
}

bool FindReplaceDialog::replaceFind()
{
    const bool replaced = replace();
    // La saisie garde son point d'insertion après le remplacement ; la recherche, elle, repart du bon côté
    return editing() && replaced ? findInEdit(start_, end_) : findNext();
}

int FindReplaceDialog::replaceAll()
{
    if (find_->text().isEmpty() || closed_ || !session_) return 0;
    if (editing()) {
        const auto [anchor, caret] = canvas_->textSelection();
        const auto m = matches(canvas_->editedText());
        if (!m.isEmpty()) replaceIn(-1, m);
        canvas_->setTextSelection(anchor, caret);
        found_ = false;
        status_->setText(tr("Recherche terminée."));
        return int(m.size());
    }
    leaveEdit();
    int count = 0;
    QList<Candidate> list = layers();
    std::ranges::sort(list, {}, &Candidate::layer);
    // Les questions d'abord : Annuler ne laisse rien de fait
    for (const Candidate& c : list)
        if (c.blocked != Pass::None && !passes(c)) return 0;
    for (const Candidate& c : list) {
        if (c.blocked != Pass::None) continue;
        const QList<QPair<int, int>> m = matches(c.layer);
        if (m.isEmpty()) continue;
        replaceIn(c.layer, m);
        count += int(m.size());
    }
    endRound();
    status_->setText(tr("Recherche terminée."));
    return count;
}

void FindReplaceDialog::done(int result)
{
    if (!closed_) {
        closed_ = true;
        show(-1);
        // Les calques choisis à l'ouverture, s'ils sont encore là
        if (session_ && !editing()) {
            const img::Document& doc = session_->doc();
            std::vector<int> now, before;
            for (int i = 0; i < doc.layerCount(); ++i) {
                if (doc.isSelected(i)) now.push_back(i);
                if (scope_.contains(doc.layer(i).uid)) before.push_back(i);
            }
            const int active = indexOf(active_);
            if (active >= 0 && (now != before || doc.activeOrNone() != active)) session_->setLayerSelection(before, active);
        }
    }
    QDialog::done(result);
}

FindReplaceDialog* openFindReplace(QWidget* parent, CanvasWidget* canvas, std::function<bool(int layer)> openEdit)
{
    auto* dlg = new FindReplaceDialog(parent, canvas->session(), canvas);
    dlg->openEdit = std::move(openEdit);
    dlg->setAttribute(Qt::WA_DeleteOnClose);
    dlg->QDialog::show(); // show(int) la cache
    return dlg;
}
