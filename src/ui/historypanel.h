// Panneau « Historique » : les instantanés du document (le premier est le document tel qu'ouvert), puis ses états ; un
// clic y revient. La colonne de gauche montre la source de la Forme d'historique ; un clic dans cette colonne la choisit.
// En bas : nouveau document d'après un état, nouvel instantané, supprimer (règles de PhotoCraft).
#pragma once

#include <QPersistentModelIndex>
#include <QPoint>
#include <QPointer>
#include <QWidget>

#include <cstdint>
#include <functional>
#include <memory>

class QListWidget;
class QListWidgetItem;
class QMenu;
class QToolButton;
class Session;

class HistoryPanel : public QWidget {
    Q_OBJECT
public:
    explicit HistoryPanel(QWidget* parent = nullptr);
    ~HistoryPanel() override;
    void setSession(Session* session);
    std::function<bool()> held; // vrai (la raison est dite) : l'historique ne bouge pas pour l'instant
    int contextChoice_ = -1; // pour les tests : l'entrée du menu du clic droit à lancer sans l'ouvrir

    void fillPanelMenu(QMenu& menu); // lignes du menu du panneau
    // Ligne de la liste de l'instantané i et de l'état i (les instantanés d'abord)
    int snapshotRow(int i) const { return i; }
    int stateRow(int i) const;
    // L'instantané choisi par un clic, tant que l'historique est resté sur l'état que ce clic a fait ; -1 sinon
    int selectedSnapshot() const;
    // Boîtes « Nouvel instantané » (Nom, De :) et « Options d'historique » ; faux si annulées
    bool newSnapshotDialog();
    bool historyOptionsDialog();
    void setStored(bool on); // « Enregistrer l'historique avec le document », après avoir dit ce que le fichier gardera
    int branchRow(int i) const; // la branche i de l'historique, −1 : la courante ; −1 si le panneau n'en montre pas
    int chooseState(int initial); // état à copier, −1 en cas d'annulation

signals:
    void copyRequested(int index, bool snapshot); // −1 : proposer l'état actuel
    void purgeFileRequested();

private:
    void deleteSnapshot(int i);
    void purge(); // « Effacer l'historique »
    void fillMenu(QMenu& menu, int row);
    void addFileRows(QMenu& menu);
    void renameBranch(int i); // −1 : la courante
    void rebuild();
    void requestThumbnail();
    bool thumbnailPending_ = false;
    void rowClicked(int row);
    void setSourceAt(int row);
    void newSnapshotClicked(bool alt);
    void deleteClicked();
    bool canDelete(int row) const;
    void deleteRow(int row);
    QPersistentModelIndex pressed_; // la ligne appuyée : le relâchement la choisit, un glisser la mène à la corbeille
    QPoint pressedAt_;
    bool dragging_ = false, passing_ = false;
    bool isSnapshotRow(int row) const;
    bool isBranchRow(int row) const;
    int indexOfRow(int row) const; // rang de l'instantané, de l'état ou de la branche de la ligne
    bool eventFilter(QObject* watched, QEvent* event) override;

    QPointer<Session> session_;
    QListWidget* list_;
    QToolButton* newDocument_;
    QToolButton* newSnapshot_;
    QToolButton* delete_;
    class HoverKeys;
    std::unique_ptr<HoverKeys> hoverKeys_; // le pointeur est sur la liste : Suppr est pour elle
    bool tabbed_ = false;                  // la liste a pris le clavier par Tab
    bool deleteKey(QEvent* event);
    // Où l'historique était à la dernière liste : elle ne défile jusqu'à l'état actuel que s'il a bougé
    struct Mark {
        const Session* session = nullptr;
        uint64_t state = 0;
        int index = -1, count = 0;
        bool operator==(const Mark&) const = default;
    } mark_;
    // Instantané choisi : son identifiant, et l'état (identifiant, nombre d'états) où le clic a mis l'historique
    struct Picked {
        uint64_t snapshot = 0, state = 0;
        int count = 0;
        bool on = false;
    } picked_;
};
