#pragma once

#include "core/drives.h"
#include "preferences.h"

#include <QTreeWidget>

#include <functional>

// Table de Préférences › Disques de travail (PhotoCraft #25980) : les disques de l'ordinateur et les dossiers ajoutés, dans l'ordre où ils
// servent, avec leur place libre. PhotoCraft met les dossiers dans une liste à part, sous la table ; ici tout l'ordre se lit d'un coup.
// Les disques se lisent une fois, à la création
class ScratchTable final : public QTreeWidget {
    Q_OBJECT
public:
    enum Column { Rank, Active, Disk, Free, Information };
    static constexpr int kPath = Qt::UserRole, kDrive = Qt::UserRole + 1; // de Disk : ce qui s'enregistre ; disque de drives_, ou -1

    explicit ScratchTable(const QList<Preferences::ScratchFolder>& folders, QWidget* parent = nullptr);
    void add(const QString& folder);                         // coché et choisi
    void setFolder(QTreeWidgetItem* item, const QString& folder);
    void move(int by);                                       // la ligne choisie
    // La liste reçue tant que rien n'a changé ; ensuite les lignes montrées, puis les disques absents
    QList<Preferences::ScratchFolder> folders() const;

    static std::function<img::DriveSurvey(const std::filesystem::path&, const std::vector<std::filesystem::path>&)> survey; // les essais donnent la leur

protected:
    QSize sizeHint() const override;
    void drawRow(QPainter* p, const QStyleOptionViewItem& option, const QModelIndex& index) const override;

private:
    struct Row {
        QString root, stored;
        QStringList names; // les dossiers enregistrés qui le nomment, stored compris
        QString free;
        bool startup = false;
        bool named(const QString& path) const;
    };
    QTreeWidgetItem* append(const QString& path, bool on, int drive);
    bool isOn(int row) const { return topLevelItem(row)->checkState(Active) == Qt::Checked; }
    void ticked(QTreeWidgetItem* item);
    void renumber();

    QList<Preferences::ScratchFolder> received_, missing_; // missing_ : sur des disques absents, gardés sans être montrés
    QList<Row> drives_;
    bool startupActive_ = false, edited_ = false, busy_ = false;
};
