// Refait une liste en gardant ses lignes : Qt ne reconnaît un double-clic que si la ligne de son premier clic existe encore, or
// ce clic choisit souvent la ligne et refait la liste
#pragma once
#include <QLineEdit>
#include <QListWidget>
#include <QSignalBlocker>

class SameRows {
public:
    explicit SameRows(QListWidget* list) : list_(list)
    {
        const QSignalBlocker block(list);
        if (list->viewport()->findChild<QLineEdit*>()) list->clear(); // un nom en cours de saisie se ferme, comme avant
        list->setCurrentRow(-1);
        list->clearSelection();
    }
    ~SameRows()
    {
        const QSignalBlocker block(list_);
        while (list_->count() > used_) delete list_->takeItem(list_->count() - 1);
    }
    SameRows(const SameRows&) = delete;
    SameRows& operator=(const SameRows&) = delete;
    // La ligne suivante, vide
    QListWidgetItem* next(const QString& text, const QIcon& icon = {})
    {
        if (used_ == list_->count()) new QListWidgetItem(list_);
        QListWidgetItem* item = list_->item(used_++);
        *item = QListWidgetItem();
        item->setText(text);
        if (!icon.isNull()) item->setIcon(icon);
        return item;
    }
    int used() const { return used_; }

private:
    QListWidget* list_;
    int used_ = 0;
};
