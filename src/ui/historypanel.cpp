#include "historypanel.h"

#include "session.h"

#include <QBoxLayout>
#include <QListWidget>
#include <QMenu>
#include <QSignalBlocker>

HistoryPanel::HistoryPanel(QWidget* parent) : QWidget(parent)
{
    auto* root = new QVBoxLayout(this);
    root->setContentsMargins(6, 6, 6, 6);
    list_ = new QListWidget;
    root->addWidget(list_);
    connect(list_, &QListWidget::currentRowChanged, this, [this](int row) {
        if (session_ && row >= 0) session_->jumpTo(row);
    });
    // Clic droit : le menu de Photoshop
    list_->setContextMenuPolicy(Qt::CustomContextMenu);
    connect(list_, &QWidget::customContextMenuRequested, this, [this](QPoint pos) {
        if (!session_) return;
        QMenu menu;
        fillMenu(menu, list_->indexAt(pos).row());
        if (contextChoice_ >= 0) { // tests : sans ouvrir le menu
            QAction* a = menu.actions().value(contextChoice_);
            contextChoice_ = -1;
            if (a && a->isEnabled()) a->trigger();
            return;
        }
        menu.exec(list_->viewport()->mapToGlobal(pos));
    });
}

void HistoryPanel::fillPanelMenu(QMenu& menu)
{
    if (session_) fillMenu(menu, list_->currentRow());
}

void HistoryPanel::fillMenu(QMenu& menu, int row)
{
    {
        const img::History& h = session_->history();
        menu.addAction(tr("Avancer d'un pas"), this, [this] { session_->redo(); })->setEnabled(h.canRedo());
        menu.addAction(tr("Reculer d'un pas"), this, [this] { session_->undo(); })->setEnabled(h.index() > 0);
        menu.addSeparator();
        menu.addAction(tr("Nouveau document"), this, [this, row] {
            // Un document d'après l'état cliqué, sans changer l'état du document
            const int current = session_->history().index();
            if (row >= 0) session_->jumpTo(row);
            emit commandRequested(QStringLiteral("image.duplicate"));
            if (session_ && row >= 0) session_->jumpTo(current);
        });
        menu.addAction(tr("Nouvel instantané…"))->setEnabled(false); // pas encore fait
        menu.addAction(tr("Supprimer"), this, [this, row] { session_->deleteHistoryFrom(row); })->setEnabled(row > 0);
        menu.addAction(tr("Effacer l'historique"), this, [this] { session_->purgeHistory(); })->setEnabled(h.count() > 1);
    }
}

void HistoryPanel::setSession(Session* session)
{
    if (session_ == session) return;
    if (session_) disconnect(session_, nullptr, this, nullptr);
    session_ = session;
    if (session_) connect(session_, &Session::historyChanged, this, &HistoryPanel::rebuild, Qt::QueuedConnection); // jamais pendant un signal de la liste
    rebuild();
}

void HistoryPanel::rebuild()
{
    const QSignalBlocker block(list_);
    list_->clear();
    if (!session_) return;
    const img::History& h = session_->history();
    for (int i = 0; i < h.count(); ++i) {
        auto* item = new QListWidgetItem(QString::fromStdString(h.label(i)), list_);
        if (i > h.index()) item->setForeground(palette().color(QPalette::Disabled, QPalette::Text)); // états rétablissables
    }
    list_->setCurrentRow(h.index());
    list_->scrollToItem(list_->currentItem());
}
