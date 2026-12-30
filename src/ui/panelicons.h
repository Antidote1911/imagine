// Colonne de panneaux réduits en icônes, comme dans Photoshop et PhotoCraft (espace de travail « Les
// indispensables » : Navigation, Historique et Formes, à gauche des panneaux ouverts). Un clic sur une icône
// déploie son groupe dans un volet à côté de la colonne ; un clic ailleurs ou Échap le referme. Faire glisser
// une icône ou un onglet du volet sort le panneau de la colonne (dragOut) : la fenêtre en fait un panneau
// ordinaire, qu'on peut ancrer ailleurs. Lâché sur la colonne, il y revient, à la place que montre le trait bleu.
// La double flèche en tête développe la colonne. La fenêtre en a plusieurs : une par colonne réduite.
#pragma once

#include <QIcon>
#include <QPointer>
#include <QSize>
#include <QString>
#include <QWidget>

#include <vector>

class QFrame;
class QLabel;
class QStackedWidget;
class QTabBar;
class QToolButton;

class PanelIcons : public QWidget {
    Q_OBJECT
public:
    struct Panel {
        QString id, title, icon;
        QWidget* content = nullptr;
    };
    explicit PanelIcons(QWidget* parent = nullptr);
    // Ajoute un groupe de panneaux (une poignée au-dessus, une icône par panneau)
    void addGroup(const std::vector<Panel>& panels) { insertGroup(static_cast<int>(groups_.size()), panels); }
    void insertGroup(int at, const std::vector<Panel>& panels);
    // Déploie le volet du panneau id, ou le replie s'il est déjà ouvert
    void toggle(const QString& id);
    void open(const QString& id);
    void close();
    QString openPanel() const { return open_; }
    // Groupes montrés par l'espace de travail : un groupe est montré si l'un de ses panneaux est dans ids
    void setShown(const QStringList& ids);
    QStringList shown() const;  // les panneaux des groupes montrés
    QStringList allPanels() const;
    std::vector<QStringList> groups() const; // les panneaux de chaque groupe, y compris ceux qui sont sortis
    bool contains(const QString& id) const { return find(id) != nullptr; }
    QWidget* flyout() const;
    QString title(const QString& id) const;
    QWidget* content(const QString& id) const;
    // Sortir un panneau de la colonne (son icône et son onglet disparaissent) ; rend son contenu
    QWidget* take(const QString& id);
    // Le remettre à sa place dans son groupe
    void restore(const QString& id);
    bool isDetached(const QString& id) const;
    // Retirer un panneau de la colonne, sans lui garder de place ; un groupe vide disparaît
    Panel remove(const QString& id);
    // Place d'un panneau lâché sur la colonne : dans un groupe, ou un nouveau groupe avant celui-ci
    struct Place {
        int group = 0, index = 0;
        bool newGroup = true;
    };
    Place placeAt(QPoint global) const;
    void insert(Place place, const std::vector<Panel>& panels);
    void showMark(QPoint global); // le trait bleu de la place sous le pointeur
    void hideMark();
    void setDragEnabled(bool on) { dragEnabled_ = on; } // faux quand l'espace de travail est verrouillé
    // Préférences › Espace de travail › « Réduire automatiquement les panneaux d'icônes » : un clic hors du volet
    // le referme (sinon il reste ouvert jusqu'à un nouveau clic sur son icône, comme dans Photoshop)
    void setAutoCollapse(bool on) { autoCollapse_ = on; }
    // Montre le groupe du panneau id dans la colonne (son icône reparaît)
    void reveal(const QString& id);
    bool isRevealed(const QString& id) const; // son icône est montrée
    // Ferme ces panneaux : leurs icônes disparaissent jusqu'à ce que reveal ou l'espace de travail les ramène
    void closePanels(const QStringList& ids);
    QStringList closedPanels() const; // les panneaux dont l'icône n'est pas montrée, hors de ceux qui sont sortis de la colonne
    // Colonne du côté gauche de la fenêtre : le volet s'ouvre à sa droite
    void setLeftSide(bool left);
    QToolButton* expandButton() const { return expand_; }

signals:
    void openChanged(const QString& id); // vide quand le volet se referme
    // L'icône ou l'onglet du panneau id est tiré hors de sa place, bouton de la souris enfoncé
    void dragOut(const QString& id, const QPoint& globalPress);
    void expandRequested();                  // double flèche, ou double-clic sur la bande de tête
    void headerMenuRequested(QPoint global); // clic droit sur la bande de tête ou la poignée d'un groupe
    void iconMenuRequested(const QString& id, QPoint global); // clic droit sur l'icône du panneau id
    void floatingDropped(const QByteArray& data, QPoint global); // fenêtre de panneaux lâchée ici (glisser du système)

protected:
    bool eventFilter(QObject* watched, QEvent* event) override;
    void mouseDoubleClickEvent(QMouseEvent* event) override;
    void contextMenuEvent(QContextMenuEvent* event) override;
    void dragEnterEvent(QDragEnterEvent* event) override;
    void dragMoveEvent(QDragMoveEvent* event) override;
    void dragLeaveEvent(QDragLeaveEvent* event) override;
    void dropEvent(QDropEvent* event) override;

private:
    struct Entry {
        Panel panel;
        QToolButton* button;
        bool detached = false;
        bool closed = false; // fermé seul, alors que son groupe est montré
    };
    struct Group {
        QLabel* grip; // une poignée par groupe
        std::vector<Entry> entries;
        bool shown = true;
    };
    Entry makeEntry(const Panel& panel);
    const Entry* find(const QString& id, int* group = nullptr) const;
    Entry* find(const QString& id, int* group = nullptr) { return const_cast<Entry*>(std::as_const(*this).find(id, group)); }
    void relayout();
    void place();
    QRect placeInWindow();
    void lift(); // au-dessus des fenêtres flottantes que le volet croise
    void updateVisibility();
    bool trackDrag(QObject* watched, QEvent* event);

    std::vector<Group> groups_;
    QString open_;
    QToolButton* expand_ = nullptr;
    QFrame* mark_ = nullptr;
    QFrame* flyout_ = nullptr;
    QPointer<QWidget> grown_; // la fenêtre flottante élargie pour le volet, et sa taille d'avant
    QSize grownFrom_;
    bool lifting_ = false;
    QTabBar* tabs_ = nullptr;
    QStackedWidget* stack_ = nullptr;
    bool left_ = false;
    bool dragEnabled_ = true;
    bool autoCollapse_ = false;
    QString pressed_; // panneau sous le bouton de la souris, tant que le glisser n'a pas commencé
    QPoint pressPos_;
};
