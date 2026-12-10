#include "historypanel.h"

#include "session.h"

#include <QBoxLayout>
#include <QListWidget>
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
