// Sélecteur ouvert en menu (formes de pinceau, formes personnalisées) que son bord droit, son bord bas et son coin
// agrandissent (PhotoCraft #26408) : le coin haut gauche reste en place pendant le glisser, la fenêtre ne sort pas de
// l'écran, et la taille est gardée d'une ouverture et d'une séance à l'autre.
#pragma once

#include <QObject>
#include <QSize>
#include <QString>

class QMenu;
class QWidget;
class QWidgetAction;

// La marque d'un coin qui change la taille d'un sélecteur : deux traits en biais, de la couleur du texte (PhotoCraft #31320)
void paintResizeCorner(QWidget* corner);

class PopupResizer : public QObject {
    Q_OBJECT
public:
    // content : le contenu du menu, avec une marge d'au moins kEdge à droite et en bas pour les poignées
    static constexpr int kEdge = 6;
    PopupResizer(QMenu* menu, QWidgetAction* action, QWidget* content, const QString& key, QSize start, QSize least);
    void restore();              // la taille gardée, au moins celle que demande le contenu
    void setEnabled(bool on);    // sans poignées : la page compacte garde la taille de son contenu
    void resizeTo(QSize size);
    void remember() const;
    QWidget* content() const { return content_; }

protected:
    bool eventFilter(QObject* object, QEvent* event) override;

private:
    void place();
    QWidgetAction* action_;
    QWidget* content_;
    QWidget* edges_[3];
    QString key_;
    QSize start_, least_;
};
