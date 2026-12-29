#pragma once

// Barre des tâches contextuelle (Photoshop, disposition de PhotoCraft) : une petite barre flottante posée sur la vue du
// document, sous ce qu'elle concerne (le texte saisi, la sélection, l'image, le cadre de transformation…). De gauche à
// droite : la poignée, les commandes de la barre, puis le menu « ⋯ » : Masquer la barre, Réinitialiser la
// position de la barre, Épingler la position de la barre, puis les lignes propres à la barre.
//
// Placement (TaskBar de PhotoCraft) : sous l'étendue de l'ancre à 12 px, alignée sur son bord gauche ou centrée, au-dessus
// quand la place manque en bas, toujours dans la vue. Glissée par la poignée, elle garde son décalage et suit l'ancre ;
// un autre contexte (un autre texte, une autre sélection, un autre calque…) la remet à sa place, sauf épinglée.
// Épinglée, elle reste où elle est. La place est la même pour toutes les barres.

#include <QFrame>
#include <QPoint>
#include <QRectF>
#include <QString>

#include <optional>

class QAction;
class QHBoxLayout;
class QMenu;
class QToolButton;

class ContextTaskBar : public QFrame {
    Q_OBJECT
public:
    enum class Align { Start, Center };
    // name : préfixe des noms d'objets (« typeTaskBar » donne typeTaskBarGrip, typeTaskBarMore, typeTaskBarMenu)
    explicit ContextTaskBar(const QString& name, QWidget* parent = nullptr);

    // Place la barre dans view (la vue sans ses règles ni ses barres de défilement) sous anchor, l'étendue de ce qu'elle concerne dans la vue. context identifie
    // ce contexte : un autre remet une barre déplacée (mais pas épinglée) à sa place automatique.
    void place(QRectF anchor, QRect view, const QString& context, Align align = Align::Center);
    void resetPosition();
    bool pinned() const { return place_.pinned; }
    void setPinned(bool on); // en gardant la barre où elle est
    bool moved() const { return place_.pinned ? place_.at.has_value() : place_.offset.has_value(); }
    void dragTo(QPoint p); // pour les tests : comme un glisser de la poignée jusqu'à p

    // La place commune à toutes les barres (retenue d'une barre à l'autre)
    struct Place {
        bool pinned = false;
        std::optional<QPoint> at;     // épinglée : coin supérieur gauche depuis celui de la vue
        std::optional<QPoint> offset; // déplacée : décalage depuis la place automatique
        QString context;
    };
    static Place& sharedPlace();

    // Outils de construction pour les barres
    static QToolButton* iconButton(const char* icon, const QString& tip);
    static QToolButton* textButton(const QString& text, const char* icon = nullptr);
    static QFrame* divider();
    // Un bouton qui déclenche a, actif comme lui
    static QToolButton* commandButton(QAction* a, const char* icon, const QString& tip);
    // Un bouton à menu : les actions données, chacune active comme sa commande
    static QToolButton* menuButton(const char* icon, const QString& tip, const QList<QAction*>& actions, QWidget* owner);

signals:
    void hideRequested(); // « Masquer la barre » du menu ⋯
    void placed(); // épinglée, désépinglée, ou déplacée épinglée : à retenir

protected:
    QHBoxLayout* body() const { return body_; }
    // Ajoute le bouton ⋯ ici ; rows : les lignes propres à la barre, après celles de la barre ; leading : avant elles
    void addMore(const QList<QAction*>& rows = {}, const QList<QAction*>& leading = {});
    bool eventFilter(QObject* watched, QEvent* e) override;

private:
    QPoint unmoved() const; // place automatique, dans la vue
    void apply();

    QString name_;
    QHBoxLayout* body_ = nullptr;
    QWidget* grip_ = nullptr;
    Place& place_;
    QRectF anchor_;
    QRect view_;
    Align align_ = Align::Center;
    QPoint dragStart_, dragOrigin_;
    bool dragging_ = false;
};

// Une barre faite de commandes du menu : chaque bouton déclenche sa commande et est actif comme elle
class CommandTaskBar : public ContextTaskBar {
    Q_OBJECT
public:
    CommandTaskBar(const QString& name, QWidget* parent = nullptr) : ContextTaskBar(name, parent) {}
    // a nul : pas encore fait ou pas possible ici, le bouton reste grisé. icon nul : bouton de texte ; withText : icône et texte
    QToolButton* addCommand(QAction* a, const char* icon, const QString& tip, bool withText = false);
    QToolButton* addText(const QString& text, const QString& objectName, const char* icon = nullptr);
    QToolButton* addMenu(const char* icon, const QString& tip, const QList<QAction*>& actions); // nul : séparateur
    void more(const QList<QAction*>& rows = {}, const QList<QAction*>& leading = {}) { addMore(rows, leading); }
    void addWidget(QWidget* w);
};
