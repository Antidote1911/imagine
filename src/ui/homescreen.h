// Accueil d'Imagine. Les deux vues partagent la liste de Fichier › Ouvrir les fichiers récents.
#pragma once

#include <QImage>
#include <QVariantMap>
#include <QWidget>

class QAbstractItemView;
class QComboBox;
class QFutureWatcherBase;
class QListView;
class QStandardItemModel;
class QToolButton;
class QTreeView;

class HomeScreen : public QWidget {
    Q_OBJECT
public:
    explicit HomeScreen(QWidget* parent = nullptr);
    static void keepStored(const QStringList& paths); // efface les vignettes gardées des fichiers qui ne sont plus dans la liste
    void setRecent(const QStringList& paths, const QVariantMap& opened, const QHash<QString, QImage>& previews);
    void setHasDocument(bool hasDocument);

signals:
    void shown();
    void newRequested();
    void openRequested();
    void returnRequested();
    void openRecent(const QString& path);
    void removeRecent(const QString& path);
    void clearRecent();

protected:
    void showEvent(QShowEvent*) override;
    void hideEvent(QHideEvent*) override;
    void mouseDoubleClickEvent(QMouseEvent*) override;
    bool eventFilter(QObject*, QEvent*) override;

private:
    void setListMode(bool list);
    void sortRecent();
    void recentMenu(QAbstractItemView* view, QPoint pos);
    void stopPreviews();

    QToolButton *home_ = nullptr, *gridButton_ = nullptr, *listButton_ = nullptr, *drop_ = nullptr;
    QWidget* controls_ = nullptr;
    QComboBox* sort_ = nullptr;
    QStandardItemModel* files_ = nullptr;
    QListView* grid_ = nullptr;
    QTreeView* list_ = nullptr;
    QFutureWatcherBase* previews_ = nullptr;
};
