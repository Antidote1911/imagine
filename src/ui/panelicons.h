// Colonne de panneaux réduits en icônes, comme dans Photoshop et PhotoCraft (espace de travail « Les
// indispensables » : Navigation, Historique et Formes, à gauche des panneaux ouverts). Un clic sur une icône
// déploie son groupe dans un volet à côté de la colonne ; un clic ailleurs ou Échap le referme. Faire glisser
// une icône ou un onglet du volet sort le panneau de la colonne (dragOut) : la fenêtre en fait un panneau
// ordinaire, qu'on peut ancrer ailleurs.
#pragma once

#include <QIcon>
#include <QString>
#include <QWidget>

#include <vector>

class QFrame;
class QStackedWidget;
class QTabBar;
class QToolButton;

class PanelIcons : public QWidget {
    Q_OBJECT
public:
    struct Panel {
        QString id, title, icon;
        QWidget* content;
    };
    explicit PanelIcons(QWidget* parent = nullptr);
    // Ajoute un groupe de panneaux (une poignée au-dessus, une icône par panneau)
    void addGroup(const std::vector<Panel>& panels);
    // Déploie le volet du panneau id, ou le replie s'il est déjà ouvert
    void toggle(const QString& id);
    void open(const QString& id);
    void close();
    QString openPanel() const { return open_; }
    // Groupes montrés par l'espace de travail : un groupe est montré si l'un de ses panneaux est dans ids
    void setShown(const QStringList& ids);
    QStringList shown() const;  // les panneaux des groupes montrés
    QStringList allPanels() const;
    QWidget* flyout() const;
    QString title(const QString& id) const;
    QWidget* content(const QString& id) const;
    // Sortir un panneau de la colonne (son icône et son onglet disparaissent) ; rend son contenu
    QWidget* take(const QString& id);
    // Le remettre à sa place dans son groupe
    void restore(const QString& id);
    bool isDetached(const QString& id) const;
    void setDragEnabled(bool on) { dragEnabled_ = on; } // faux quand l'espace de travail est verrouillé
    // Préférences › Espace de travail › « Réduire automatiquement les panneaux d'icônes » : un clic hors du volet
    // le referme (sinon il reste ouvert jusqu'à un nouveau clic sur son icône, comme dans Photoshop)
    void setAutoCollapse(bool on) { autoCollapse_ = on; }
    // Montre le groupe du panneau id dans la colonne (son icône reparaît)
    void reveal(const QString& id);
    bool isRevealed(const QString& id) const; // son icône est montrée

signals:
    void openChanged(const QString& id); // vide quand le volet se referme
    // L'icône ou l'onglet du panneau id est tiré hors de sa place, bouton de la souris enfoncé
    void dragOut(const QString& id, const QPoint& globalPress);

protected:
    bool eventFilter(QObject* watched, QEvent* event) override;

private:
    struct Entry {
        Panel panel;
        int group;
        QToolButton* button;
        bool detached = false;
    };
    std::vector<QWidget*> grips_; // une poignée par groupe
    const Entry* find(const QString& id) const;
    void place();
    void updateVisibility();
    bool trackDrag(QObject* watched, QEvent* event);

    std::vector<Entry> entries_;
    int groups_ = 0;
    QString open_;
    QFrame* flyout_ = nullptr;
    QTabBar* tabs_ = nullptr;
    QStackedWidget* stack_ = nullptr;
    std::vector<bool> groupShown_;
    bool dragEnabled_ = true;
    bool autoCollapse_ = false;
    QString pressed_; // panneau sous le bouton de la souris, tant que le glisser n'a pas commencé
    QPoint pressPos_;
};
