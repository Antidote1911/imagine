// Enregistrer sans figer la fenêtre (PhotoCraft #2017, #3389) : une copie du document s'écrit dans un autre fil. Une seule écriture à
// la fois ; ce qui dépend du fichier (fermer, quitter, enregistrer de nouveau, exporter…) attend sa fin par waitForSave.
#include "mainwindow.h"

#include "canvaswidget.h"
#include "documentio.h"
#include "session.h"
#include "core/colormanage.h"
#include "core/parallel.h"

#include <QApplication>
#include <QFileInfo>
#include <QHBoxLayout>
#include <QLabel>
#include <QProgressBar>
#include <QStatusBar>
#include <QTimer>
#include <QToolButton>

#include <atomic>
#include <future>
#include <thread>

// MainWindow::lateSave_
struct LateSave {
    QPointer<Session> session;
    MainWindow::WriteDone done;
    MainWindow::Written written;
    std::atomic<bool> cancel{false};
    bool cancelled = false;
    std::promise<void> promise;
    std::future<void> ended;
    std::thread thread;
    quint64 id = 0;
};

MainWindow::Written MainWindow::written(const WriteWork& work)
{
    Written w;
    try {
        work(w);
    } catch (const std::bad_alloc&) {
        w.ok = false;
        w.error = tr("Mémoire insuffisante.");
    } catch (const std::exception& e) {
        w.ok = false;
        w.error = QString::fromLocal8Bit(e.what());
    }
    return w;
}

void MainWindow::writeLate(Session* s, const QString& path, bool cancellable, WriteWork work, WriteDone done)
{
    auto save = std::make_shared<LateSave>();
    LateSave* const job = save.get();
    job->session = s;
    job->done = std::move(done);
    job->ended = job->promise.get_future();
    job->id = ++lateSaveId_;
    job->thread = std::thread(img::withColorSettings([this, job, cancellable, work = std::move(work)]() mutable {
        try {
            const img::CancelScope scope(cancellable ? &job->cancel : nullptr);
            job->written = written(work);
        } catch (const img::Cancelled&) {
            job->cancelled = true;
        }
        work = {}; // la copie du document ne sert plus à ce fil
        QMetaObject::invokeMethod(this, [this, id = job->id] { endLateSave(id, false); }, Qt::QueuedConnection);
        job->promise.set_value();
    }));
    lateSave_ = std::move(save);
    // Une écriture courte se finit ici, comme avant
    if (job->ended.wait_for(std::chrono::milliseconds(saveWaitMs)) == std::future_status::ready) return endLateSave(job->id, true);
    if (!saveProgress_) {
        saveProgress_ = new QWidget;
        saveProgress_->setObjectName(QStringLiteral("saveProgress"));
        auto* row = new QHBoxLayout(saveProgress_);
        row->setContentsMargins(0, 0, 0, 0);
        row->addWidget(new QLabel);
        auto* bar = new QProgressBar;
        bar->setRange(0, 0);
        bar->setTextVisible(false);
        bar->setFixedSize(90, 10);
        row->addWidget(bar);
        auto* cancel = new QToolButton;
        cancel->setText(tr("Annuler"));
        cancel->setAutoRaise(true);
        cancel->setToolTip(tr("Arrêter l'enregistrement et garder l'ancien fichier"));
        connect(cancel, &QToolButton::clicked, this, &MainWindow::cancelLateSave);
        row->addWidget(cancel);
        statusBar()->addPermanentWidget(saveProgress_);
    }
    auto* label = saveProgress_->findChild<QLabel*>(Qt::FindDirectChildrenOnly);
    label->setTextFormat(Qt::PlainText);
    label->setText(tr("Enregistrement de « %1 »…").arg(QFileInfo(path).fileName()));
    auto* cancel = saveProgress_->findChild<QToolButton*>();
    cancel->setVisible(cancellable);
    cancel->setEnabled(true);
    saveProgress_->show();
    for (CanvasWidget* view : viewsOf(s)) updateTabTitle(view);
}

bool MainWindow::savingLate(const Session* s) const { return lateSave_ && (!s || lateSave_->session == s); }

void MainWindow::cancelLateSave()
{
    if (!lateSave_) return;
    lateSave_->cancel = true; // sans effet une fois l'ancien fichier en train d'être remplacé
    if (saveProgress_) saveProgress_->findChild<QToolButton*>()->setEnabled(false);
}

// Un geste, un menu ou une boîte : le résultat attend, pour ne rien changer sous la main de l'utilisateur
bool MainWindow::busyForSave(bool documents) const
{
    if (QApplication::mouseButtons() != Qt::NoButton || QApplication::activeModalWidget() || QApplication::activePopupWidget()) return true;
    for (int i = 0; i < area_->count(); ++i) {
        const CanvasWidget* c = canvasAt(i);
        if (c && (c->pointerBusy() || (documents && (c->isEditingText() || c->isTransforming())))) return true;
    }
    return false;
}

// now : tout de suite
void MainWindow::endLateSave(quint64 id, bool now)
{
    if (!lateSave_ || lateSave_->id != id) return;
    if (!now && busyForSave(false)) {
        QTimer::singleShot(100, this, [this, id] { endLateSave(id, false); });
        return;
    }
    const std::shared_ptr<LateSave> save = std::move(lateSave_);
    save->thread.join();
    if (saveProgress_) saveProgress_->hide();
    if (save->session)
        for (CanvasWidget* view : viewsOf(save->session)) updateTabTitle(view);
    if (save->cancelled) {
        statusBar()->showMessage(tr("Enregistrement annulé."), 6000);
        return;
    }
    save->done(save->session, save->written);
    runAfterSaves(now);
}

// Objets liés, scripts, fichiers d'images : ils changent des documents, qu'un texte ou une transformation en cours fait attendre
void MainWindow::runAfterSaves(bool now)
{
    if (afterSaves_.empty()) return;
    if (!now && busyForSave(true)) {
        QTimer::singleShot(250, this, [this] { runAfterSaves(false); });
        return;
    }
    for (const auto& run : std::exchange(afterSaves_, {})) run();
}

bool MainWindow::waitForSave()
{
    const bool waited = lateSave_ != nullptr;
    if (waited) {
        QApplication::setOverrideCursor(Qt::WaitCursor);
        lateSave_->ended.wait();
        QApplication::restoreOverrideCursor();
        endLateSave(lateSave_->id, true);
    }
    runAfterSaves(true);
    return waited;
}

// La fenêtre disparaît : le fichier se finit, sans plus personne à prévenir
void MainWindow::dropLateSave()
{
    if (documentio::beforeOverwrite) documentio::beforeOverwrite = nullptr;
    afterSaves_.clear();
    if (!lateSave_) return;
    lateSave_->thread.join();
    lateSave_.reset();
}
