// Panneau « Calques », disposé comme celui de Photoshop : filtre, mode de fusion et opacité, verrous et
// fond, liste (œil à gauche, vignette du calque, vignette du masque de fusion, nom), boutons du bas. Ce qui
// n'est pas encore fait est grisé.
//
// Clics sur les vignettes, comme dans Photoshop : clic, la vignette devient la cible des outils ; Maj + clic
// sur le masque, l'active ou le désactive ; clic entre les deux, lie ou délie le masque ; Ctrl + clic, la
// sélection devient la transparence du calque ou le masque.
//
// Arrière-plan : nom en italique et cadenas ; un clic sur le cadenas ou un double-clic le change en calque.
//
// Groupes : triangle pour ouvrir ou fermer, contenu en retrait. Ctrl + clic sur une ligne l'ajoute à la
// sélection ou l'en retire, Maj + clic sélectionne une plage.
#pragma once

#include <QPointer>
#include <QWidget>

#include <vector>

class QComboBox;
class QListWidget;
class QSpinBox;
class QTimer;
class QToolButton;
class Session;

class LayersPanel : public QWidget {
    Q_OBJECT
public:
    explicit LayersPanel(QWidget* parent = nullptr);
    void setSession(Session* session);

    // Ce qu'un clic sur une vignette demande (voir plus haut).
    enum class Click { LayerThumb, MaskThumb, MaskToggle, Link, SelectPixels, SelectMask, Expand, Toggle, Range,
                       Unlock,      // clic sur le cadenas de l'arrière-plan : il devient « Calque 0 »
                       FromBackground }; // double-clic sur l'arrière-plan : boîte « Nouveau calque »

private:
    void rebuild();
    void updateThumbnails();
    int layerIndexOfRow(int row) const; // la liste montre le calque du haut en premier
    std::vector<int> visibleLayers() const; // calques affichés (hors groupes fermés), du haut vers le bas
    void dropped(int start, int toRow);     // une ligne glissée ailleurs dans la liste
    void clicked(int row, Click what);

    QPointer<Session> session_;
    QComboBox* blend_;
    QSpinBox* opacity_;
    QListWidget* list_;
    QWidget *header_, *footer_;
    QTimer* opacityCommit_; // valide le réglage d'opacité une fois qu'il ne bouge plus
    QToolButton* locks_[4] = {}; // pixels transparents, pixels de l'image, position, tout
    QToolButton* addMask_ = nullptr;
    std::vector<int> rows_;      // index du calque de chaque ligne
};
