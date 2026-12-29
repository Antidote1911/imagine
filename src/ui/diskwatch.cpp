#include "diskwatch.h"

#include "actionspanel.h"
#include "canvaswidget.h"
#include "documentarea.h"
#include "mainwindow.h"
#include "session.h"

#include <QApplication>
#include <QCryptographicHash>
#include <QFile>
#include <QFileInfo>
#include <QMessageBox>
#include <QPushButton>
#include <QStatusBar>

#include <algorithm>

struct DiskWatch::Look {
    QPointer<Session> session;
    QString path;
    std::optional<Stamp> known, last, settled;
    QByteArray digest;
    // Trouvés dans l'autre fil
    std::optional<Stamp> now;
    bool changed = false, same = false;
};

namespace {
// Vide si le fichier ne se lit pas, ou change pendant la lecture
QByteArray digestOf(const QString& path, const DiskWatch::Stamp& stamp)
{
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly)) return {};
    QCryptographicHash hash(QCryptographicHash::Blake2b_256);
    if (!hash.addData(&file)) return {};
    return Session::fileStampOf(path) == stamp ? hash.result() : QByteArray();
}
} // namespace

DiskWatch::DiskWatch(MainWindow* window) : QObject(window), w_(window)
{
    pool_.setMaxThreadCount(1);
    timer_.setInterval(1000);
    connect(&timer_, &QTimer::timeout, this, &DiskWatch::tick);
}

DiskWatch::~DiskWatch() { pool_.waitForDone(); }

void DiskWatch::setOn(bool on)
{
    if (on == timer_.isActive()) return;
    if (on) timer_.start();
    else timer_.stop(); // une question en attente le reste
}

void DiskWatch::tick()
{
    if (!looking_) {
        std::vector<Track> kept;
        std::vector<Look> looks;
        std::vector<Session*> open;
        for (int i = 0; i < w_->area_->count(); ++i)
            if (CanvasWidget* c = w_->canvasAt(i); c && std::ranges::find(open, c->session()) == open.end()) open.push_back(c->session());
        for (Session* s : open) {
            const QString path = s->path();
            if (path.isEmpty() || !QFileInfo(path).isAbsolute() || s->fileReplaced()) continue;
            const auto at = std::ranges::find_if(tracks_, [&](const Track& t) { return t.session == s && t.path == path; });
            Track t = at != tracks_.end() ? *at : Track{.session = s, .path = path};
            if (t.known != s->fileStamp()) t = {.session = s, .path = path, .known = s->fileStamp()}; // Imagine l'a lu ou écrit depuis
            if (t.known) looks.push_back({.session = s, .path = path, .known = t.known, .last = t.last, .settled = t.settled, .digest = t.digest});
            kept.push_back(std::move(t));
        }
        tracks_ = std::move(kept);
        if (!looks.empty()) {
            looking_ = true;
            pool_.start([this, looks = std::move(looks)]() mutable {
                for (Look& l : looks) {
                    l.now = Session::fileStampOf(l.path);
                    if (!l.now) continue; // absent un moment, le temps qu'on le remplace
                    if (l.now == l.known) {
                        if (l.digest.isEmpty()) l.digest = digestOf(l.path, *l.now);
                    } else if (l.now == l.last && l.now != l.settled) {
                        const QByteArray d = digestOf(l.path, *l.now);
                        l.same = !d.isEmpty() && d == l.digest;
                        l.changed = !d.isEmpty() && !l.same;
                    }
                }
                QMetaObject::invokeMethod(this, [this, looks = std::move(looks)] { looked(looks); }, Qt::QueuedConnection);
            });
        }
    }
    act();
}

void DiskWatch::looked(const std::vector<Look>& looks)
{
    looking_ = false;
    for (const Look& l : looks) {
        const auto t = std::ranges::find_if(tracks_, [&](const Track& one) { return l.session && one.session == l.session && one.path == l.path && one.known == l.known; });
        if (t == tracks_.end() || l.session->fileStamp() != l.known) continue;
        t->last = l.now;
        t->digest = l.digest;
        if (l.same) t->settled = l.now;
        if (l.changed) t->changed = l.now;
    }
    act();
}

// Ni boîte, ni menu, ni bouton tenu, ni geste, texte ou transformation en cours, ni action jouée
bool DiskWatch::quiet() const
{
    if (!timer_.isActive() || acting_ || QApplication::activeModalWidget() || QApplication::activePopupWidget() || QApplication::mouseButtons() != Qt::NoButton || w_->actionsPanel_->playing())
        return false;
    const CanvasWidget* c = w_->currentCanvas();
    return !c || (!c->pointerBusy() && !c->isEditingText() && !c->isTransforming());
}

void DiskWatch::act()
{
    if (!quiet()) return;
    acting_ = true;
    for (size_t i = 0; i < tracks_.size(); ++i) {
        Track& t = tracks_[i];
        if (!t.changed) continue;
        Session* s = t.session;
        if (!s || s->path() != t.path || s->fileStamp() != t.known || Session::fileStampOf(t.path) != t.changed) { // plus la version du fichier
            t.changed.reset();
            continue;
        }
        if (s->isTransforming() || s->isLate() || w_->savingLate(s)) continue;
        if (!s->isModified()) {
            const Track one = t;
            t.settled = t.changed;
            t.changed.reset();
            reload(one);
            break; // la liste a pu changer ; les autres au prochain passage
        }
        if (w_->currentSession() != s) continue;
        const Track one = t;
        t.settled = t.changed;
        t.changed.reset();
        QMessageBox box(QMessageBox::Question, tr("Fichier modifié"), tr("« %1 » a changé sur le disque. Le recharger ?").arg(QFileInfo(one.path).fileName()), QMessageBox::Cancel, w_);
        box.setObjectName(QStringLiteral("reloadChanged"));
        box.setTextFormat(Qt::PlainText);
        box.setInformativeText(tr("Les modifications faites depuis le dernier enregistrement seront perdues."));
        QPushButton* yes = box.addButton(tr("Recharger"), QMessageBox::AcceptRole);
        box.setDefaultButton(yes);
        box.exec();
        if (box.clickedButton() == yes && one.session) reload(one);
        break;
    }
    acting_ = false;
}

void DiskWatch::reload(Track t)
{
    // La date d'avant la lecture : une version écrite pendant celle-ci sera vue au passage suivant
    const std::optional<Stamp> now = Session::fileStampOf(t.path);
    const QString name = QFileInfo(t.path).fileName();
    QString failure;
    if (now && w_->reloadDocument(t.session, tr("Mise à jour à partir du fichier"), &failure)) {
        if (t.session) t.session->setFileStamp(now);
        w_->statusBar()->showMessage(tr("« %1 » rechargé : il a changé sur le disque.").arg(name), 10000);
    } else if (now) w_->statusBar()->showMessage(tr("« %1 » a changé sur le disque et ne peut pas être lu : %2").arg(name, failure), 10000);
}
