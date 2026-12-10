// Panneau « Calques », disposé comme celui de Photoshop : filtre, mode de fusion et opacité, verrous et
// fond, liste (œil à gauche, vignette, nom), boutons du bas. Ce qui n'est pas encore fait est grisé.
#pragma once

#include <QPointer>
#include <QWidget>

class QComboBox;
class QListWidget;
class QSpinBox;
class QTimer;
class Session;

class LayersPanel : public QWidget {
    Q_OBJECT
public:
    explicit LayersPanel(QWidget* parent = nullptr);
    void setSession(Session* session);

private:
    void rebuild();
    void updateThumbnails();
    int layerIndexOfRow(int row) const; // la liste montre le calque du haut en premier

    QPointer<Session> session_;
    QComboBox* blend_;
    QSpinBox* opacity_;
    QListWidget* list_;
    QWidget *header_, *footer_;
    QTimer* opacityCommit_; // valide le réglage d'opacité une fois qu'il ne bouge plus
};
