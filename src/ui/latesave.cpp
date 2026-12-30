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
#include <QDialog>
#include <QHBoxLayout>
#include <QLabel>
#include <QProgressBar>
#include <QPushButton>
#include <QStatusBar>
#include <QTimer>
#include <QToolButton>
#include <QVBoxLayout>

#include <atomic>
#include <future>
#include <thread>

namespace {
QProgressBar* progressBar()
{
    auto* bar = new QProgressBar;
    bar->setRange(0, 0);
    bar->setTextVisible(false);
    bar->setFixedHeight(10);
    return bar;
}

// La barre va et vient tant que l'avancement n'est pas connu. 100 % : le fichier est en place
void showProgress(QProgressBar* bar, QLabel* percent, int done)
{
    const int now = std::min(done / 10, 99);
    bar->setRange(0, now > 0 ? 100 : 0);
    bar->setValue(now);
    percent->setText(now > 0 ? MainWindow::tr("%1 %").arg(now) : QString());
}
} // namespace

// MainWindow::lateSave_
struct LateSave {
    QPointer<Session> session;
    MainWindow::WriteDone done;
    MainWindow::Written written;
    std::atomic<bool> cancel{false};
    std::atomic<int> progress{0}; // en millièmes ; 0 : ce format ne le dit pas, ou pas encore
    bool cancelled = false, cancellable = false;
    QString path;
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
    job->path = path;
    job->cancellable = cancellable;
    job->thread = std::thread(img::withColorSettings([this, job, cancellable, work = std::move(work)]() mutable {
        try {
            const img::CancelScope scope(cancellable ? &job->cancel : nullptr);
            const img::ProgressScope told(&job->progress);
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
        auto* bar = progressBar();
        bar->setFixedWidth(90);
        row->addWidget(bar);
        auto* percent = new QLabel;
        percent->setObjectName(QStringLiteral("savePercent"));
        percent->setMinimumWidth(percent->fontMetrics().horizontalAdvance(QStringLiteral("00 %")));
        row->addWidget(percent);
        auto* timer = new QTimer(saveProgress_);
        connect(timer, &QTimer::timeout, this, [this, bar, percent, timer] {
            if (lateSave_) showProgress(bar, percent, lateSave_->progress.load(std::memory_order_relaxed));
            else timer->stop();
        });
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
    showProgress(saveProgress_->findChild<QProgressBar*>(), saveProgress_->findChild<QLabel*>(QStringLiteral("savePercent")), 0);
    saveProgress_->findChild<QTimer*>()->start(100);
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

// Une boîte au lieu du curseur d'attente : la fenêtre se redessine et montre l'avancement, mais rien ne change dans le document
void MainWindow::watchSave(Watch why)
{
    if (!lateSave_) return;
    const quint64 id = lateSave_->id;
    const auto ended = [this, id] { return !lateSave_ || lateSave_->id != id || lateSave_->ended.wait_for(std::chrono::seconds(0)) == std::future_status::ready; };
    if (!ended()) {
        const bool all = why == Watch::SaveAll;
        QDialog box(this);
        box.setObjectName(why == Watch::Closing ? QStringLiteral("saveBeforeClosing") : all ? QStringLiteral("saveAllProgress") : QStringLiteral("saveStepProgress"));
        box.setWindowTitle(why == Watch::Closing ? tr("Fermer le document") : all ? tr("Tout enregistrer") : tr("Enregistrer"));
        auto* column = new QVBoxLayout(&box);
        const QString text = tr("Enregistrement de « %1 »…").arg(QFileInfo(lateSave_->path).fileName());
        auto* label = new QLabel(all && saveAllCount_ > 1 ? text + QLatin1Char('\n') + tr("Document %1 sur %2").arg(saveAllAt_).arg(saveAllCount_) : text);
        label->setTextFormat(Qt::PlainText);
        column->addWidget(label);
        auto* row = new QHBoxLayout;
        auto* bar = progressBar();
        bar->setMinimumWidth(260);
        row->addWidget(bar, 1);
        auto* percent = new QLabel;
        percent->setMinimumWidth(percent->fontMetrics().horizontalAdvance(QStringLiteral("00 %")));
        row->addWidget(percent);
        column->addLayout(row);
        auto* cancel = new QPushButton(tr("Annuler"));
        cancel->setToolTip(all ? tr("Finir ce document et ne pas enregistrer les suivants") : tr("Arrêter l'enregistrement et garder l'ancien fichier"));
        cancel->setVisible(all ? saveAllAt_ < saveAllCount_ : lateSave_->cancellable);
        column->addWidget(cancel, 0, Qt::AlignRight);
        connect(cancel, &QPushButton::clicked, &box, &QDialog::reject);
        QTimer timer;
        connect(&timer, &QTimer::timeout, &box, [&] {
            if (ended()) return box.accept();
            showProgress(bar, percent, lateSave_->progress.load(std::memory_order_relaxed));
        });
        timer.start(50);
        while (!ended()) {
            if (box.exec() == QDialog::Accepted || !cancel->isEnabled() || cancel->isHidden()) continue;
            if (all) saveAllStopped_ = true;
            else if (!ended()) cancelLateSave();
            cancel->setEnabled(false); // la boîte reste jusqu'à la fin de l'écriture
        }
    }
    waitForSave();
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
