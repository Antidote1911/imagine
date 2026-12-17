#include "findreplace.h"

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
#include <QVBoxLayout>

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

FindReplaceDialog::FindReplaceDialog(QWidget* parent, Session* session) : QDialog(parent), session_(session)
{
    setWindowTitle(tr("Rechercher et remplacer du texte"));
    const img::Document& doc = session->doc();
    for (int i = 0; i < doc.layerCount(); ++i)
        if (doc.isSelected(i)) scope_.append(i);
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
    all_ = check(tr("Rechercher dans tous les calques"), QStringLiteral("findAllLayers"), true);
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
        layer_ = -1;
        one->setEnabled(false);
        both->setEnabled(false);
    });
    for (QCheckBox* c : {all_, forward_, case_, whole_, accents_}) connect(c, &QCheckBox::toggled, this, [this] { layer_ = -1; });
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
        found(false);
        QMessageBox::information(this, windowTitle(), n ? tr("Recherche terminée. %n remplacement(s) effectué(s).", nullptr, n) : tr("Recherche terminée."));
    });
}

QList<int> FindReplaceDialog::layers() const
{
    const img::Document& doc = session_->doc();
    QList<int> out;
    for (int i = 0; i < doc.layerCount(); ++i) {
        const img::Layer& l = doc.layer(i);
        if (!l.text || !doc.shown(i) || (l.allLocks() & img::LockAll)) continue; // masqué ou entièrement verrouillé : sauté
        if (!all_->isChecked() && !scope_.contains(i)) continue;
        out.append(i);
    }
    if (!forward_->isChecked()) std::reverse(out.begin(), out.end());
    return out;
}

QList<QPair<int, int>> FindReplaceDialog::matches(int layer) const
{
    const img::Layer& l = session_->doc().layer(layer);
    return findTextMatches(QString::fromStdString(l.text->text), find_->text(), case_->isChecked(), whole_->isChecked(), accents_->isChecked());
}

bool FindReplaceDialog::findNext()
{
    const QList<int> list = layers();
    if (list.isEmpty() || find_->text().isEmpty()) return false;
    const bool forward = forward_->isChecked();
    // Départ : le calque de l'occurrence trouvée, sinon le calque actif (ou le premier calque de texte après lui)
    int start = 0;
    const int from = layer_ >= 0 ? layer_ : session_->doc().active();
    if (const int k = int(list.indexOf(from)); k >= 0) start = k;
    else
        for (int k = 0; k < list.size(); ++k)
            if (forward ? list[k] > from : list[k] < from) {
                start = k;
                break;
            }
    for (int step = 0; step <= list.size(); ++step) {
        const int layer = list[(start + step) % list.size()];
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
            if (session_->doc().activeOrNone() != layer) session_->setActiveLayer(layer);
            status_->setText(tr("Trouvé dans « %1 ».").arg(QString::fromStdString(session_->doc().layer(layer).name)));
            return true;
        }
    }
    layer_ = -1;
    status_->setText(tr("Recherche terminée."));
    return false;
}

bool FindReplaceDialog::replaceIn(int layer, const QList<QPair<int, int>>& ranges)
{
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
    return true;
}

bool FindReplaceDialog::replace()
{
    if (layer_ < 0) return false;
    // L'occurrence doit être toujours là
    if (!matches(layer_).contains(QPair<int, int>{start_, end_})) return false;
    const QPair<int, int> found{start_, end_};
    end_ = start_ + int(change_->text().size());
    if (!forward_->isChecked()) end_ = start_; // vers l'arrière : on repart du début du remplacement
    return replaceIn(layer_, {found});
}

bool FindReplaceDialog::replaceFind()
{
    replace();
    return findNext();
}

int FindReplaceDialog::replaceAll()
{
    int count = 0;
    QList<int> list = layers();
    std::sort(list.begin(), list.end());
    for (int layer : list) {
        const QList<QPair<int, int>> m = matches(layer);
        if (m.isEmpty()) continue;
        replaceIn(layer, m);
        count += int(m.size());
    }
    layer_ = -1;
    status_->setText(tr("Recherche terminée."));
    return count;
}

bool runFindReplace(QWidget* parent, Session* session)
{
    FindReplaceDialog dlg(parent, session);
    dlg.exec();
    return true;
}
