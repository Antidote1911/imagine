#include "findreplace.h"

#include "canvaswidget.h"
#include "core/document.h"
#include "core/textlayer.h"
#include "session.h"

#include <QCheckBox>
#include <QFormLayout>
#include <QGridLayout>
#include <QHBoxLayout>
#include <QLabel>
#include <QLineEdit>
#include <QMessageBox>
#include <QPushButton>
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
        if (doc.isSelected(i)) scope_.append(i);
    active_ = doc.activeOrNone();
    editing_ = canvas_ && canvas_->isEditingText();
    auto* main = new QHBoxLayout(this);
    auto* left = new QVBoxLayout;
    auto* form = new QFormLayout;
    find_ = new QLineEdit;
    find_->setObjectName(QStringLiteral("findWhat"));
    find_->setMaxLength(255);
    change_ = new QLineEdit;
    change_->setObjectName(QStringLiteral("changeTo"));
    change_->setMaxLength(255);
    form->addRow(tr("Rechercher :"), find_);
    form->addRow(tr("Remplacer par :"), change_);
    left->addLayout(form);
    const auto check = [](const QString& text, const QString& name, bool on) {
        auto* c = new QCheckBox(text);
        c->setObjectName(name);
        c->setChecked(on);
        return c;
    };
    all_ = check(tr("Rechercher dans tous les calques"), QStringLiteral("findAllLayers"), !editing_);
    all_->setEnabled(!editing_);
    forward_ = check(tr("Vers l'avant"), QStringLiteral("findForward"), true);
    case_ = check(tr("Respecter la casse"), QStringLiteral("findCase"), false);
    whole_ = check(tr("Mot entier"), QStringLiteral("findWhole"), false);
    accents_ = check(tr("Ignorer les accents"), QStringLiteral("findAccents"), false);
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
        buttons->addWidget(b);
        return b;
    };
    QPushButton* done = button(tr("Terminé"), QStringLiteral("findDone"));
    QPushButton* next = button(tr("Rechercher le suivant"), QStringLiteral("findNext"));
    QPushButton* one = button(tr("Remplacer"), QStringLiteral("findReplace"));
    QPushButton* all = button(tr("Tout remplacer"), QStringLiteral("findReplaceAll"));
    QPushButton* both = button(tr("Rechercher/Remplacer"), QStringLiteral("findReplaceFind"));
    buttons->addStretch();
    main->addLayout(buttons);
    next->setDefault(true);
    for (QPushButton* b : {next, one, all, both}) b->setEnabled(false);
    connect(find_, &QLineEdit::textChanged, this, [=, this](const QString& t) {
        for (QPushButton* b : {next, all}) b->setEnabled(!t.isEmpty());
        endRound();
        one->setEnabled(false);
        both->setEnabled(false);
    });
    for (QCheckBox* c : {all_, forward_, case_, whole_, accents_})
        connect(c, &QCheckBox::toggled, this, [=, this] { // une autre recherche
            endRound();
            one->setEnabled(false);
            both->setEnabled(false);
        });
    connect(done, &QPushButton::clicked, this, &QDialog::accept);
    const auto found = [=, this](bool ok) {
        one->setEnabled(ok);
        both->setEnabled(ok);
    };
    connect(next, &QPushButton::clicked, this, [=, this] { found(findNext()); });
    connect(one, &QPushButton::clicked, this, [=, this] {
        replace();
        found(false);
    });
    connect(both, &QPushButton::clicked, this, [=, this] { found(replaceFind()); });
    connect(all, &QPushButton::clicked, this, [=, this] {
        const int n = replaceAll();
        if (closed_) return;
        found(false);
        QMessageBox::information(this, windowTitle(), n ? tr("Recherche terminée. %n remplacement(s) effectué(s).", nullptr, n) : tr("Recherche terminée."));
    });
}

QList<FindReplaceDialog::Candidate> FindReplaceDialog::layers() const
{
    const img::Document& doc = session_->doc();
    QList<Candidate> out;
    for (int i = 0; i < doc.layerCount(); ++i) {
        const img::Layer& l = doc.layer(i);
        if (!l.text || (!all_->isChecked() && !scope_.contains(i))) continue;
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
        // Annuler reprend les remplacements de la boîte, si rien ne les a suivis
        show(-1);
        const auto& history = session_->history();
        if (committed_ && !history.canRedo() && history.stateId(history.index()) == state_) session_->deleteHistoryFrom(history.index());
        committed_ = false;
        done(QDialog::Rejected);
        return false;
    }
    if (never->isChecked()) QSettings().setValue(key, true);
    if (box.clickedButton() == skipAll || never->isChecked()) skipAll_.append(int(c.blocked));
    return true;
}

void FindReplaceDialog::show(int layer)
{
    if (!canvas_ || editing_) return;
    if (layer < 0) canvas_->showTextMatch({});
    else canvas_->showTextMatch(CanvasWidget::TextMatch{session_->doc().layer(layer).uid, start_, end_});
}

void FindReplaceDialog::endRound()
{
    layer_ = origin_ = -1;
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
        start_ = hit->first, end_ = hit->second;
        canvas_->setTextSelection(start_, end_);
    }
    status_->setText(hit ? QString() : tr("Recherche terminée."));
    return found_;
}

bool FindReplaceDialog::findNext()
{
    if (find_->text().isEmpty() || closed_) return false;
    if (editing_) {
        const auto [anchor, caret] = canvas_->textSelection();
        return findInEdit(std::min(anchor, caret), std::max(anchor, caret));
    }
    const QList<Candidate> list = layers();
    const bool forward = forward_->isChecked();
    // Départ : le calque de l'occurrence trouvée, sinon le calque actif (ou le premier calque de texte après lui) ; avec
    // plusieurs calques choisis, le premier d'entre eux
    int start = 0;
    const int from = layer_ >= 0 ? layer_ : !all_->isChecked() && scope_.size() > 1 ? -1 : session_->doc().activeOrNone();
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
        if (origin_ < 0) origin_ = layer;
        else if (searched && layer == origin_) break; // le parcours a fait le tour
        searched = true;
        const QList<QPair<int, int>> m = matches(layer);
        const bool same = step == 0 && layer == layer_;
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
            layer_ = layer, start_ = hit->first, end_ = hit->second;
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

bool FindReplaceDialog::replaceIn(int layer, const QList<QPair<int, int>>& ranges)
{
    if (editing_) {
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
    session_->setLayerText(layer, t);
    // Un seul état d'historique pour toute la boîte
    if (committed_) session_->amendLast();
    else session_->commit(tr("Rechercher et remplacer"));
    committed_ = true;
    state_ = session_->history().stateId(session_->history().index());
    return true;
}

bool FindReplaceDialog::replace()
{
    if (!found_) return false;
    // L'occurrence doit être toujours là
    if (!(editing_ ? matches(canvas_->editedText()) : matches(layer_)).contains(QPair<int, int>{start_, end_})) return false;
    const QPair<int, int> replaced{start_, end_};
    end_ = start_ + int(change_->text().size());
    if (!forward_->isChecked()) end_ = start_; // vers l'arrière : on repart du début du remplacement
    found_ = false;
    show(-1);
    return replaceIn(layer_, {replaced});
}

bool FindReplaceDialog::replaceFind()
{
    const bool replaced = replace();
    // La saisie garde son point d'insertion après le remplacement ; la recherche, elle, repart du bon côté
    return editing_ && replaced ? findInEdit(start_, end_) : findNext();
}

int FindReplaceDialog::replaceAll()
{
    if (find_->text().isEmpty() || closed_) return 0;
    if (editing_) {
        const auto [anchor, caret] = canvas_->textSelection();
        const auto m = matches(canvas_->editedText());
        if (!m.isEmpty()) replaceIn(-1, m);
        canvas_->setTextSelection(anchor, caret);
        found_ = false;
        status_->setText(tr("Recherche terminée."));
        return int(m.size());
    }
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
        // Les calques choisis à l'ouverture
        const img::Document& doc = session_->doc();
        std::vector<int> now, before(scope_.begin(), scope_.end());
        for (int i = 0; i < doc.layerCount(); ++i)
            if (doc.isSelected(i)) now.push_back(i);
        if (!editing_ && active_ >= 0 && active_ < doc.layerCount() && (now != before || doc.activeOrNone() != active_)) session_->setLayerSelection(before, active_);
    }
    QDialog::done(result);
}

bool runFindReplace(QWidget* parent, Session* session, CanvasWidget* canvas)
{
    FindReplaceDialog dlg(parent, session, canvas);
    dlg.exec();
    return true;
}
